#include "app/lights.hpp"

#include <cstring>

#include "app/tools/animation_parameter.hpp"
#include "app/input/keypad.hpp"
#include "app/input/ir_remote.hpp"
#include "app/animation/rainbow.hpp"
#include "app/settings/animation_record.hpp"
#include "app/lights/led_intensity.hpp"
#include "app/lights/status_leds.hpp"


namespace
{

enum
{
    SOURCE_ID_KEYPAD = 0,
    SOURCE_ID_IR_REMOTE = 1,
};

inline std::size_t changeAnimation(std::size_t current, int dir)
{
    return setCyclicParameter<std::size_t, AnimationStorage::SLOT_COUNT - 1>(current, dir,
        Animation::ChangeType::RELATIVE);
}

inline Flags<Animation::RenderFlag> makeRenderFlags(Music::Result music_result)
{
    Flags<Animation::RenderFlag> flags;
    switch (music_result)
    {
    case Music::Result::CHANGE: flags.setFlag(Animation::RenderFlag::NOTE_CHANGED); break;
    case Music::Result::STOPPED: flags.setFlag(Animation::RenderFlag::MUSIC_STOPPED); break;
    default: break;
    }
    return flags;
}

}  // namespace


Lights::Lights():
    records_(io_.eeprom()),
    settings_store_(records_)
{
}

bool Lights::initialize()
{
    if (!io_.initialize())
        return false;

    // Keypad and IR Receiver are now managed by Input and their respective
    // Input Sources, no need to manage them further here
    input_.createSource<KeypadSource>(SOURCE_ID_KEYPAD, &io_.keypad());
    input_.createSource<IrRemoteSource>(SOURCE_ID_IR_REMOTE, &io_.irReceiver());

    records_.reinitialize();
    settings_store_.initialize();

    return true;
}

void Lights::step(std::uint32_t current_time)
{
    // Update the LED controller with the buffer rendered in the previous step
    io_.ledController().update(leds_[flip_controller_.updateBuffer()].abstractPtr());
    // Update the input sources and push events to the event queue
    input_.update(current_time, &event_queue_);

    handleEvents();
    {
        Flags<Animation::RenderFlag> flags;

        // Handle music
        {
            const auto music_result = handleMusic();
            flags |= makeRenderFlags(music_result);
        }

        // Render animation
        {
            auto & render_buffer = leds_[flip_controller_.renderBuffer()];
            const bool new_frame = animation_->render(render_buffer.abstractPtr(), flags);
            if (new_frame)
            {
                modifier_.modify(render_buffer.abstractPtr());
                flip_controller_.flip();
            }
        }
    }
    handleStatusLeds();
}

void Lights::runBackgroundTasks(std::uint32_t current_time)
{
    io_.run(current_time);
    records_.run(current_time);

    {
        settings_store_.run(current_time);
        const auto op = settings_store_.pendingOperation();
        if (decltype(op)::NONE != op)
        {
            const auto length = handleSettingsOperation(op, settings_store_.pendingOperationRecord());
            settings_store_.finishPendingOperation(length);
        }
    }

    {
        const auto & eeprom = io_.eeprom();
        lights::storageLedUpdate(&status_leds_, eeprom.isReadPending(), eeprom.isWritePending());
    }
}

void Lights::handleEvents()
{
    while (true)
    {
        const auto [ev, cnt] = event_queue_.peek();
        if (0 == cnt)
            break;
        const auto * const e_end = ev + cnt;
        for (const auto * e = ev; e != e_end; ++e)
        {
            switch (e->type())
            {
            case EventType::KEY_EVENT:
                handleInputEvent(e->param<Input::EventParam>());
                break;
            default: break;
            }
        }
        event_queue_.release(cnt);
    }
}

Music::Result Lights::handleMusic()
{
    const auto result = music_.play();
    switch (result)
    {
    case Music::Result::CHANGE:
        io_.buzzer().playNote(music_.currentNote());
        break;
    case Music::Result::NONE:
    case Music::Result::STOPPED:
    case Music::Result::PRE_CHANGE:
        io_.buzzer().stopNote();
        break;
    case Music::Result::PLAYING:
        break;
    }
    return result;
}

bool Lights::handleInputEvent(const Input::EventParam & e)
{
    if (0 == (e.flags & Input::KeyState::PRESS))
        return false;
    if (SOURCE_ID_IR_REMOTE == e.source_id)
        lights::playIrReceiverLed(&status_leds_);
    switch (e.key)
    {
    case Input::KeyId::KEY_RIGHT:
        if (!animation_->setParamater(Animation::PRIMARY, 1, Animation::ChangeType::RELATIVE))
        {
            switchAnimation(1);
            settings_store_.markMainSettingsDirty();
        }
        else
            settings_store_.markAnimationSettingsDirty(animation_.slotId());
        return true;
    case Input::KeyId::KEY_LEFT:
        if (!animation_->setParamater(Animation::PRIMARY, -1, Animation::ChangeType::RELATIVE))
        {
            switchAnimation(-1);
            settings_store_.markMainSettingsDirty();
        }
        else
            settings_store_.markAnimationSettingsDirty(animation_.slotId());
        return true;
    case Input::KeyId::KEY_UP:
        animation_->setParamater(Animation::SECONDARY, 1, Animation::ChangeType::RELATIVE);
        settings_store_.markAnimationSettingsDirty(animation_.slotId());
        return true;
    case Input::KeyId::KEY_DOWN:
        animation_->setParamater(Animation::SECONDARY, -1, Animation::ChangeType::RELATIVE);
        settings_store_.markAnimationSettingsDirty(animation_.slotId());
        return true;
    case Input::KeyId::KEY_O:
        music_.change(1);
        return true;
    case Input::KeyId::KEY_X:
        music_.change(-1);
        return true;
    case Input::KeyId::KEY_0:
        modifier_.next();
        settings_store_.markMainSettingsDirty();
        return true;

    case Input::KeyId::KEY_1:
        {
            const auto order_id = static_cast<std::uint8_t>(io_.ledController().order());
            const auto new_order_id =
                setCyclicParameter<std::uint8_t, driver::LedController::LED_ORDER_COUNT - 1>(
                    order_id, 1, Animation::ChangeType::RELATIVE);
            io_.ledController().configure(static_cast<driver::LedController::LedOrder>(new_order_id),
                io_.ledController().intensity());
            settings_store_.markMainSettingsDirty();
        }
        return true;

    case Input::KeyId::KEY_2:
        {
            const auto intensity = io_.ledController().intensity();
            io_.ledController().configure(io_.ledController().order(), cycleLedIntensity(intensity));
            settings_store_.markMainSettingsDirty();
        }
        return true;

    default:
        return false;
    }

    return false;
}

void Lights::handleStatusLeds()
{
    const bool new_status_leds = status_leds_.run();
    if (new_status_leds)
    {
        auto & status_leds = io_.statusLeds();
        auto led_states = status_leds_.ledStates();
        for (std::size_t i = 0; i != StatusLeds::LED_COUNT; ++i)
        {
            const bool led_on = 0u != (led_states & 0x1u);
            led_states >>= 1u;
            status_leds.setLed(static_cast<StatusLeds::LedId>(i), led_on);
        }
        status_leds.update();
    }
}

std::size_t Lights::handleSettingsOperation(SettingsStore::PendingOperation op, SettingsStore::RecordId record_id)
{
    static constexpr std::uint8_t MAIN_SETTINGS_RECORD_VERSION = 1u;

    struct MainSettings
    {
        std::uint8_t version = MAIN_SETTINGS_RECORD_VERSION;

        std::uint8_t animation_id = 0;
        std::uint8_t modifier_id = 0;
        std::uint8_t reserved_0_[2] = {0};

        std::uint8_t color_order = static_cast<std::uint8_t>(driver::LedController::LedOrder::ORDER_RGB);
        std::uint8_t reserved_1_[1] = {0};
        std::uint8_t intensity = driver::LedController::DEFAULT_INTENSITY;
        std::uint8_t reserved_2_[1] = {0};

        std::uint8_t reserved_3_[16] = {0};
    };

    switch (op)
    {
    case SettingsStore::PendingOperation::NONE:
        break;

    case SettingsStore::PendingOperation::DESERIALIZE:
        {
            const auto data = records_.getRecordData();
            if (SettingsStore::MAIN_SETTINGS_RECORD_ID == record_id)
            {
                if (data.size() != sizeof(MainSettings))
                    return 0ul;

                MainSettings settings;
                std::memcpy(&settings, data.data(), sizeof(settings));

                if (MAIN_SETTINGS_RECORD_VERSION != settings.version)
                    return 0ul;

                animation_.change(settings.animation_id);
                if (!modifier_.setId(settings.modifier_id))
                    modifier_.setId(0u);

                io_.ledController().configure(static_cast<driver::LedController::LedOrder>(settings.color_order),
                    settings.intensity);

                return sizeof(MainSettings);
            }
            else if (record_id >= SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID &&
                record_id < SettingsStore::END_ANIMATION_SETTINGS_RECORD_ID)
            {
                const auto slot_id = static_cast<AnimationStorage::AnimationSlotId>(
                    record_id - SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID);
                auto & slot = animation_.slot(slot_id);

                const bool restored = settings::read(data, &slot);
                if (restored && slot_id == animation_.slotId())
                    animation_.restoreCurrentSlot();
                return restored;  // TODO
            }
        }
        break;

    case SettingsStore::PendingOperation::SET_DEFAULT:
        if (SettingsStore::MAIN_SETTINGS_RECORD_ID == record_id)
        {
            const MainSettings defaults;
            animation_.change(defaults.animation_id);
            if (!modifier_.setId(defaults.modifier_id))
                modifier_.setId(0u);

            io_.ledController().configure(static_cast<driver::LedController::LedOrder>(defaults.color_order),
                defaults.intensity);

            return sizeof(defaults);
        }
        else if (record_id >= SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID &&
            record_id < SettingsStore::END_ANIMATION_SETTINGS_RECORD_ID)
        {
            const auto slot_id = static_cast<AnimationStorage::AnimationSlotId>(
                record_id - SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID);
            if (slot_id == animation_.slotId())
                animation_.initializeCurrentSlot();
            else
                return animation_.loadDefaultInto(slot_id);
            return true;  // TODO
        }
        break;

    case SettingsStore::PendingOperation::SERIALIZE:
            {
            auto buffer = records_.writeRecordBuffer();

            if (SettingsStore::MAIN_SETTINGS_RECORD_ID == record_id)
            {
                MainSettings settings;
                if (buffer.size() < sizeof(settings))
                    return 0ul;
                settings.animation_id = static_cast<std::uint8_t>(animation_.slotId());
                settings.modifier_id = modifier_.getId();
                settings.color_order = static_cast<std::uint8_t>(io_.ledController().order());
                settings.intensity = io_.ledController().intensity();
                std::memcpy(buffer.data(), &settings, sizeof(settings));
                return sizeof(settings);
            }
            else if (record_id >= SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID &&
                record_id < SettingsStore::END_ANIMATION_SETTINGS_RECORD_ID)
            {
                const auto slot_id = static_cast<AnimationStorage::AnimationSlotId>(
                    record_id - SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID);
                if (slot_id == animation_.slotId())
                    animation_.storeCurrentSlot();

                return settings::write(buffer, &(animation_.slot(slot_id)));
            }
        }
        break;
    }
    return 0ul;
}

void Lights::switchAnimation(int dir)
{
    const std::size_t next_id = changeAnimation(animation_.slotId(), dir);
    animation_.change(next_id);
}

