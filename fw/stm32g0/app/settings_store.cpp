#include "app/settings_store.hpp"

#include <cstring>

#include "tools/next_state.hpp"
#include "app/main.hpp"


#define MODULE "Store: "


namespace
{

using RecordId = SettingsStore::RecordId;


inline void finishInitialization(Records * records)
{
    // Start searching for next empty record page for writing after the page with record ID 0
    const auto main_record_page_id = records->getRecordPage(SettingsStore::MAIN_SETTINGS_RECORD_ID);
    if (Records::INVALID_PAGE_ID != main_record_page_id)
        records->setNextPage(main_record_page_id);
}

inline RecordId nextRecordId(RecordId record_id)
{
    switch (record_id)
    {
    case SettingsStore::INVALID_RECORD_ID:
        return SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID;
    case SettingsStore::FIRST_ANIMATION_SETTINGS_RECORD_ID ... SettingsStore::END_ANIMATION_SETTINGS_RECORD_ID - 2u:
        return record_id + 1u;
    // Always write the main settings record after the last animation settings record
    case SettingsStore::END_ANIMATION_SETTINGS_RECORD_ID - 1u:
        return SettingsStore::MAIN_SETTINGS_RECORD_ID;

    // Terminate
    case SettingsStore::MAIN_SETTINGS_RECORD_ID:
        return SettingsStore::INVALID_RECORD_ID;
    default:
        return SettingsStore::INVALID_RECORD_ID;
    }
}

}  // namespace


void SettingsStore::initialize()
{
    dirty_flags_.fill(false);
    acknowledged_dirty_flags_.fill(false);
    new_change_ = false;
    state_ = State::RESET;
}

void SettingsStore::run(std::uint32_t current_time)
{
    if (records_.isError())
    {
        if (State::FAILED != state_)
        {
            logger().log<Logger::Level::ERROR, MODULE "Records error %u in state %u">(
                static_cast<std::uint32_t>(records_.error()), static_cast<std::uint32_t>(state_));
            state_ = State::FAILED;
            timer_.start(current_time);
            return;
        }
    }

    if (State::RESET == state_)
    {
        state_ = State::UNINITIALIZED;
        timer_.start(current_time);
    }

    if (records_.isBusy() && (State::FAILED != state_))
    {
        if (timer_.hasElapsed(current_time, STORAGE_TIMEOUT_MS))
        {
            logger().log<Logger::Level::ERROR, MODULE "Records timeout in state %u">(
                static_cast<std::uint32_t>(state_));
            state_ = State::FAILED;
            timer_.start(current_time);
        }
        return;
    }

    // Only handle non-FAILED states when records are IDLE and not in error
    while (true)
    {
        NextState<State> next_state{};
        switch (state_)
        {
        case State::RESET:
            next_state.continueTo(State::UNINITIALIZED);
            break;

        case State::UNINITIALIZED:
            finishInitialization(&records_);
            current_record_id_ = INVALID_RECORD_ID;
            logger().log<Logger::Level::TRACE, MODULE "Loading settings">();
            next_state.yieldTo(State::READING);
            break;

        case State::READING:
            if (INVALID_RECORD_ID != current_record_id_)
            {
                if (current_record_id_ == records_.getCurrentRecordId())
                {
                    const bool restored = readCurrentRecord();
                    if (restored)
                        logger().log<Logger::Level::TRACE, MODULE "Loaded R# %u">(current_record_id_);
                    else
                    {
                        setDefaultForCurrentRecord();
                        logger().log<Logger::Level::WARNING, MODULE "Failed to load R# %u">(current_record_id_);
                    }
                }
                else
                {
                    const bool loaded = setDefaultForCurrentRecord();
                    if (loaded)
                        logger().log<Logger::Level::TRACE, MODULE "Loaded defaults for R# %u">(current_record_id_);
                    else
                        logger().log<Logger::Level::WARNING, MODULE "Failed to load defaults for R# %u">(
                            current_record_id_);
                }
            }
            current_record_id_ = nextRecordId(current_record_id_);
            if (INVALID_RECORD_ID == current_record_id_)
            {
                // Any pending dirty flags are most likely not valid anymore
                dirty_flags_.fill(false);
                acknowledged_dirty_flags_.fill(false);
                new_change_ = false;
                logger().log<Logger::Level::TRACE, MODULE "Settings loaded">();
                next_state.yieldTo(State::IDLE);
            }
            else
            {
                if (Records::INVALID_PAGE_ID == records_.getRecordPage(current_record_id_))
                {
                    // Skip reading the non-existing record, its default value will be loaded
                    next_state.yieldTo(State::READING);
                }
                else
                {
                    const bool started = records_.beginRead(current_record_id_);
                    if (!started)
                    {
                        logger().log<Logger::Level::ERROR, MODULE "Failed to begin read R# %u">(current_record_id_);
                        next_state.yieldTo(State::FAILED);
                    }
                    else
                        next_state.yieldTo(State::READING);
                }
            }
            break;

        case State::IDLE:
            if (new_change_)
            {
                new_change_ = false;
                next_state.yieldTo(State::DIRTY);
            }
            break;

        case State::DIRTY:
            if (new_change_)
            {
                new_change_ = false;
                next_state.yieldTo(State::DIRTY);
            }
            else if (timer_.hasElapsed(current_time, SETTINGS_UPDATE_DELAY_MS))
            {
                acknowledged_dirty_flags_ = dirty_flags_;
                // Always write the main settings record first
                acknowledged_dirty_flags_.set(MAIN_SETTINGS_RECORD_ID);
                dirty_flags_.fill(false);
                current_record_id_ = INVALID_RECORD_ID;
                logger().log<Logger::Level::TRACE, MODULE "Saving settings">();
                next_state.yieldTo(State::WRITING);
            }
            break;

        case State::WRITING:
            {
                RecordId next_record_id = current_record_id_;
                do
                {
                    next_record_id = nextRecordId(next_record_id);

                } while (INVALID_RECORD_ID != next_record_id &&
                    !acknowledged_dirty_flags_.get(next_record_id));
                current_record_id_ = next_record_id;
            }
            if (INVALID_RECORD_ID == current_record_id_)
            {
                acknowledged_dirty_flags_.fill(false);
                logger().log<Logger::Level::TRACE, MODULE "Settings saved">();
                next_state.continueTo(State::IDLE);
            }
            else
            {
                const std::size_t length = writeCurrentRecord();
                if (0u == length)
                {
                    logger().log<Logger::Level::ERROR, MODULE "Failed to prepare R# %u">(current_record_id_);
                    next_state.yieldTo(State::FAILED);
                }
                else
                {
                    const bool started = records_.beginWrite(current_record_id_, length);
                    if (started)
                    {
                        logger().log<Logger::Level::TRACE, MODULE "Saving R# %u">(current_record_id_);
                        next_state.yieldTo(State::WRITING);
                    }
                    else
                    {
                        logger().log<Logger::Level::ERROR, MODULE "Failed to begin write R# %u">(current_record_id_);
                        next_state.yieldTo(State::FAILED);
                    }
                }
            }
            break;

        case State::FAILED:
            if (timer_.hasElapsed(current_time, RETRY_INTERVAL_MS))
            {
                logger().log<Logger::Level::TRACE, MODULE "Retrying initialization">();
                records_.reinitialize();
                next_state.yieldTo(State::UNINITIALIZED);
            }
            break;
        }

        // Handle transitions
        if (next_state.hasValue())
        {
            // Handle new states
            switch (next_state)
            {
            default:
                break;
            case State::UNINITIALIZED:
            case State::READING:
            case State::DIRTY:
            case State::WRITING:
            case State::FAILED:
                timer_.start(current_time);
                break;
            }
            state_ = next_state;
        }
        if (!next_state.doContinue())
            break;
    }
}

bool SettingsStore::readCurrentRecord()
{
    const auto data = records_.getRecordData();
    if (MAIN_SETTINGS_RECORD_ID == current_record_id_)
    {
        if (data.size() != sizeof(MainSettings))
            return false;

        MainSettings settings;
        std::memcpy(&settings, data.data(), sizeof(settings));

        animation_storage_.change(settings.animation_id);

        return true;
    }
    else if (current_record_id_ >= FIRST_ANIMATION_SETTINGS_RECORD_ID &&
        current_record_id_ < END_ANIMATION_SETTINGS_RECORD_ID)
    {
        const auto slot_id = static_cast<AnimationStorage::AnimationSlotId>(
            current_record_id_ - FIRST_ANIMATION_SETTINGS_RECORD_ID);
        auto & slot = animation_storage_.slot(slot_id);

        const bool restored = slot.setConfigData(data.data(), data.size());
        if (restored && slot_id == animation_storage_.slotId())
            animation_storage_.restoreCurrentSlot();
        return restored;
    }
    return false;
}

bool SettingsStore::setDefaultForCurrentRecord()
{
    if (MAIN_SETTINGS_RECORD_ID == current_record_id_)
    {
        const MainSettings defaults;
        animation_storage_.change(defaults.animation_id);
        return true;
    }
    else if (current_record_id_ >= FIRST_ANIMATION_SETTINGS_RECORD_ID &&
        current_record_id_ < END_ANIMATION_SETTINGS_RECORD_ID)
    {
        const auto slot_id = static_cast<AnimationStorage::AnimationSlotId>(
            current_record_id_ - FIRST_ANIMATION_SETTINGS_RECORD_ID);
        if (slot_id == animation_storage_.slotId())
            animation_storage_.initializeCurrentSlot();
        else
            return animation_storage_.loadDefaultInto(slot_id);
        return true;
    }
    return false;
}

std::size_t SettingsStore::writeCurrentRecord()
{
    auto buffer = records_.writeRecordBuffer();

    if (MAIN_SETTINGS_RECORD_ID == current_record_id_)
    {
        MainSettings settings;
        if (buffer.size() < sizeof(settings))
            return 0;
        settings.animation_id = static_cast<std::uint8_t>(animation_storage_.slotId());
        std::memcpy(buffer.data(), &settings, sizeof(settings));
        return sizeof(settings);
    }
    else if (current_record_id_ >= FIRST_ANIMATION_SETTINGS_RECORD_ID &&
        current_record_id_ < END_ANIMATION_SETTINGS_RECORD_ID)
    {
        const auto slot_id = static_cast<AnimationStorage::AnimationSlotId>(
            current_record_id_ - FIRST_ANIMATION_SETTINGS_RECORD_ID);
        if (slot_id == animation_storage_.slotId())
            animation_storage_.storeCurrentSlot();

        const auto [data, size] = animation_storage_.slot(slot_id).configData();
        if (0u == size || size > buffer.size())
            return 0;
        std::memcpy(buffer.data(), data, size);
        return size;
    }

    return 0;
}
