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

    /** @brief The pending operation for the settings store */
    enum class PendingOperation
    {
        NONE = 0,
        DESERIALIZE,
        SET_DEFAULT,
        SERIALIZE,
    };

    static constexpr std::uint32_t SETTINGS_UPDATE_DELAY_MS = 10000ul;
    static constexpr std::uint32_t RETRY_INTERVAL_MS = 10000ul;
    static constexpr std::uint32_t STORAGE_TIMEOUT_MS = 2000ul;

    static constexpr std::size_t INVALID_RECORD_LENGTH = 0x80000000;

    static constexpr RecordId INVALID_RECORD_ID = Records::INVALID_RECORD_ID;
    static constexpr RecordId MAIN_SETTINGS_RECORD_ID = 0u;
    static constexpr RecordId FIRST_ANIMATION_SETTINGS_RECORD_ID = 16u;
    static constexpr RecordId END_ANIMATION_SETTINGS_RECORD_ID = FIRST_ANIMATION_SETTINGS_RECORD_ID +
            static_cast<RecordId>(AnimationStorage::SLOT_COUNT);

    static_assert(FIRST_ANIMATION_SETTINGS_RECORD_ID + AnimationStorage::SLOT_COUNT <= Records::MAX_RECORDS,
        "Too many settings records");
    static_assert(AnimationStorage::SLOT_COUNT <= 256u, "Animation slot ID does not fit in main settings");

    explicit SettingsStore(Records & records):
        records_(records)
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

    PendingOperation pendingOperation() const
    {
        switch (state_)
        {
        case State::READING_DESERIALIZE:
            return PendingOperation::DESERIALIZE;
        case State::READING_SET_DEFAULT:
            return PendingOperation::SET_DEFAULT;
        case State::WRITING_SERIALIZE:
            return PendingOperation::SERIALIZE;
        default:
            return PendingOperation::NONE;
        }
    }

    RecordId pendingOperationRecord() const { return current_record_id_; }

    void finishPendingOperation(std::size_t length)
    {
        record_length_ = length;
    }

private:
    using RecordsFlags = BitArray<Records::MAX_RECORDS>;

    enum class State: std::uint8_t
    {
        RESET = 0u,
        UNINITIALIZED,
        READING,
        READING_BUSY,
        READING_DESERIALIZE,
        READING_SET_DEFAULT,
        IDLE,
        DIRTY,
        WRITING,
        WRITING_SERIALIZE,
        WRITING_BUSY,
        FAILED,
    };

    Records & records_;

    RecordId current_record_id_ = 0;
    State state_ = State::RESET;
    bool new_change_ = false;
    RecordsFlags dirty_flags_;
    RecordsFlags acknowledged_dirty_flags_;
    Timer timer_;
    std::size_t record_length_ = INVALID_RECORD_LENGTH;
};

#endif  // APP_SETTINGS_STORE_HPP_
