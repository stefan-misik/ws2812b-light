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
    current_record_id_ = INVALID_RECORD_ID;
    state_ = State::RESET;
    record_length_ = INVALID_RECORD_LENGTH;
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
            logger().log<Logger::Level::TRACE, MODULE "Loading settings">();
            current_record_id_ = INVALID_RECORD_ID;
            next_state.yieldTo(State::READING);
            break;

        case State::READING:
            if (INVALID_RECORD_ID != current_record_id_)
            {
                // Reset dirty flags of the record that was just deserialized or
                // set to default, so that it is not written again
                if (current_record_id_ < dirty_flags_.SIZE)
                    dirty_flags_.reset(current_record_id_);
            }
            current_record_id_ = nextRecordId(current_record_id_);
            if (INVALID_RECORD_ID == current_record_id_)
            {
                logger().log<Logger::Level::TRACE, MODULE "Settings loaded">();
                next_state.continueTo(State::IDLE);
            }
            else
            {
                if (Records::INVALID_PAGE_ID == records_.getRecordPage(current_record_id_))
                {
                    // No page with given record ID exists, prompt user to read the defaults
                    next_state.yieldTo(State::READING_SET_DEFAULT);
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
                        next_state.yieldTo(State::READING_BUSY);
                }
            }
            break;

        case State::READING_BUSY:
            if (current_record_id_ == records_.getCurrentRecordId())
            {
                // Prompt user to deserialize the data
                next_state.yieldTo(State::READING_DESERIALIZE);
            }
            else
            {
                // Record somehow failed to load, this is defensive step, prompt user to read the defaults
                logger().log<Logger::Level::ERROR, MODULE "Unexpected R# %u while reading R# %u">(
                    records_.getCurrentRecordId(), current_record_id_);
                next_state.yieldTo(State::READING_SET_DEFAULT);
            }
            break;

        case State::READING_DESERIALIZE:
            if (INVALID_RECORD_LENGTH != record_length_)
            {
                if (0 != record_length_)
                {
                    logger().log<Logger::Level::TRACE, MODULE "Loaded R# %u">(current_record_id_);
                    next_state.continueTo(State::READING);
                }
                else
                {
                    logger().log<Logger::Level::WARNING, MODULE "Failed to load R# %u">(current_record_id_);
                    // Failed to read the record, prompt user to read the defaults
                    next_state.yieldTo(State::READING_SET_DEFAULT);
                }
            }
            else
                timer_.start(current_time);
            break;

        case State::READING_SET_DEFAULT:
            if (INVALID_RECORD_LENGTH != record_length_)
            {
                logger().log<Logger::Level::TRACE, MODULE "Set defaults R# %u">(current_record_id_);
                next_state.continueTo(State::READING);
            }
            else
                timer_.start(current_time);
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
                // Always write the main settings record
                acknowledged_dirty_flags_.set(MAIN_SETTINGS_RECORD_ID);
                dirty_flags_.fill(false);
                logger().log<Logger::Level::TRACE, MODULE "Saving settings">();
                current_record_id_ = INVALID_RECORD_ID;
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
                logger().log<Logger::Level::TRACE, MODULE "Settings saved">();
                next_state.continueTo(State::IDLE);
            }
            else
            {
                // Prompt user to serialize the data
                next_state.yieldTo(State::WRITING_SERIALIZE);
            }
            break;

        case State::WRITING_SERIALIZE:
            if (INVALID_RECORD_LENGTH != record_length_)
            {
                if (0 == record_length_)
                {
                    logger().log<Logger::Level::ERROR, MODULE "Failed to prepare R# %u">(current_record_id_);
                    next_state.yieldTo(State::FAILED);
                }
                else
                {
                    const bool started = records_.beginWrite(current_record_id_, record_length_);
                    if (started)
                    {
                        logger().log<Logger::Level::TRACE, MODULE "Saving R# %u">(current_record_id_);
                        next_state.yieldTo(State::WRITING_BUSY);
                    }
                    else
                    {
                        logger().log<Logger::Level::ERROR, MODULE "Failed to begin write R# %u">(current_record_id_);
                        next_state.yieldTo(State::FAILED);
                    }
                }
            }
            else
                timer_.start(current_time);
            break;

        case State::WRITING_BUSY:
            if (current_record_id_ == records_.getCurrentRecordId())
            {
                // Finished writing
                next_state.continueTo(State::WRITING);
            }
            else
            {
                // Record somehow failed to load, this is defensive step, prompt user to read the defaults
                logger().log<Logger::Level::ERROR, MODULE "Unexpected R# %u while writing R# %u">(
                    records_.getCurrentRecordId(), current_record_id_);
                next_state.yieldTo(State::FAILED);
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
            case State::IDLE:
                acknowledged_dirty_flags_.fill(false);
                new_change_ = dirty_flags_.isAnySet();
                break;

            case State::UNINITIALIZED:
            case State::READING:
            case State::READING_BUSY:
            case State::DIRTY:
            case State::WRITING:
            case State::WRITING_BUSY:
            case State::FAILED:
                timer_.start(current_time);
                break;

            case State::READING_DESERIALIZE:
            case State::READING_SET_DEFAULT:
            case State::WRITING_SERIALIZE:
                record_length_ = INVALID_RECORD_LENGTH;
                timer_.start(current_time);
                break;
            }
            state_ = next_state;
        }
        if (!next_state.doContinue())
            break;
    }
}
