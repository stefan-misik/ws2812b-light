/**
 * @file
 */

#ifndef APP_SETTINGS_STORE_HPP_
#define APP_SETTINGS_STORE_HPP_

#include <cstddef>
#include <cstdint>

#include "tools/timer.hpp"
#include "tools/bit_array.hpp"
#include "app/records.hpp"
#include "app/animation_storage.hpp"


/**
 * @brief Persist the selected animation slot and its per-slot configurations
 */
class SettingsStore
{
public:
    using RecordId = Records::RecordId;

    static constexpr std::uint32_t SETTINGS_UPDATE_DELAY_MS = 10000ul;
    static constexpr std::uint32_t RETRY_INTERVAL_MS = 10000ul;
    static constexpr std::uint32_t STORAGE_TIMEOUT_MS = 2000ul;

    static constexpr RecordId INVALID_RECORD_ID = Records::INVALID_RECORD_ID;
    static constexpr RecordId MAIN_SETTINGS_RECORD_ID = 0u;
    static constexpr RecordId FIRST_ANIMATION_SETTINGS_RECORD_ID = 16u;
    static constexpr RecordId END_ANIMATION_SETTINGS_RECORD_ID = FIRST_ANIMATION_SETTINGS_RECORD_ID +
            static_cast<RecordId>(AnimationStorage::SLOT_COUNT);

    static_assert(FIRST_ANIMATION_SETTINGS_RECORD_ID + AnimationStorage::SLOT_COUNT <= Records::MAX_RECORDS,
        "Too many settings records");
    static_assert(AnimationStorage::SLOT_COUNT <= 256u, "Animation slot ID does not fit in main settings");

    explicit SettingsStore(Records & records, AnimationStorage & animation_storage):
        records_(records),
        animation_storage_(animation_storage)
    { }

    /** @brief Initialize the settings store */
    void initialize();

    void markMainSettingsDirty()
    {
        dirty_flags_.set(MAIN_SETTINGS_RECORD_ID);
        new_change_ = true;
    }

    bool markAnimationSettingsDirty(AnimationStorage::AnimationSlotId slot_id)
    {
        if (static_cast<std::size_t>(slot_id) >= AnimationStorage::SLOT_COUNT)
            return false;
        const std::size_t record_id = FIRST_ANIMATION_SETTINGS_RECORD_ID + static_cast<std::size_t>(slot_id);
        dirty_flags_.set(record_id);
        new_change_ = true;
        return true;
    }

    /**
     * @brief Run the settings store
     *
     * @param current_time The current time in milliseconds
     */
    void run(std::uint32_t current_time);

private:
    using RecordsFlags = BitArray<Records::MAX_RECORDS>;

    enum class State: std::uint8_t
    {
        RESET = 0u,
        UNINITIALIZED,
        READING,
        IDLE,
        DIRTY,
        WRITING,
        FAILED,
    };

    struct MainSettings
    {
        std::uint8_t animation_id = 0;
    };

    Records & records_;
    AnimationStorage & animation_storage_;

    RecordId current_record_id_ = 0;
    State state_ = State::RESET;
    bool new_change_ = false;
    RecordsFlags dirty_flags_;
    RecordsFlags acknowledged_dirty_flags_;
    Timer timer_;

    /**
     * @brief Read the configuration from the current record
     */
    bool readCurrentRecord();

    /**
     * @brief Set the default configuration for the current record
     */
    bool setDefaultForCurrentRecord();

    /** @brief Prepare and begin writing the current record */
    std::size_t writeCurrentRecord();
};

#endif  // APP_SETTINGS_STORE_HPP_
