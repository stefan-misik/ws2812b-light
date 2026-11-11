#include "app/records.hpp"

#include <cstring>
#include <limits>
#include <span>
#include <algorithm>

#include "tools/next_state.hpp"
#include "app/records/crc.hpp"
#include "app/records/header.hpp"
#include "app/main.hpp"


#define MODULE "Records: "


namespace
{

using RecordId = Records::RecordId;
using PageId = Records::PageId;
using TocEntry = Records::TocEntry;

constexpr auto INVALID_RECORD_ID = Records::INVALID_RECORD_ID;


inline std::uint16_t pageCrc(std::span<const std::uint8_t> page, std::size_t length)
{
    Crc crc;
    crc.update(page.data(), CRC_OFFSET);
    crc.update(page.data() + Records::RECORD_HEADER_SIZE, length);
    return static_cast<std::uint16_t>(static_cast<Crc::Type>(crc));
}

inline bool isPageTaken(std::span<const TocEntry> toc, PageId page_id)
{
    return std::any_of(toc.begin(), toc.end(),
        [page_id](const TocEntry & entry)
        {
            return entry.page_id == page_id;
        });
}

RecordId isValidRecord(std::span<const std::uint8_t> page)
{
    if (page.size() < Records::RECORD_HEADER_SIZE)
        return INVALID_RECORD_ID;
    const auto record_id = readRecordId(page.data());
    if (record_id >= Records::MAX_RECORDS)
        return INVALID_RECORD_ID;
    const std::size_t length = readRecordLength(page.data());
    if ((length + Records::RECORD_HEADER_SIZE) > page.size())
        return INVALID_RECORD_ID;
    if (readRecordCrc(page.data()) != pageCrc(page, length))
        return INVALID_RECORD_ID;
    return record_id;
}

inline PageId incrementPage(const driver::i2c::Cat24cx & eeprom, PageId current)
{
    const PageId next = current + 1;
    return next >= eeprom.pageCount() ? 0 : next;
}

}  // namespace

bool Records::beginRead(RecordId record_id)
{
    if (record_id >= MAX_RECORDS)
        return false;
    if (isBusy())
        return false;
    current_record_id_ = record_id;
    sub_state_ = 0;
    state_ = State::REQUEST_READING;
    return true;
}

bool Records::beginWrite(RecordId record_id, std::size_t data_length)
{
    if (record_id >= MAX_RECORDS)
        return false;
    if (isBusy())
        return false;
    if (data_length > std::numeric_limits<std::uint16_t>::max())
        return false;
    current_record_id_ = record_id;
    sub_state_ = data_length;
    state_ = State::REQUEST_WRITING;
    return true;
}

bool Records::beginFormat()
{
    if (isBusy())
        return false;
    current_record_id_ = INVALID_RECORD_ID;
    sub_state_ = 0;
    state_ = State::REQUEST_FORMATTING;
    return true;
}

std::span<const std::uint8_t> Records::getRecordData()
{
    if (eeprom_.isBusy() || isBusy())
        return {};
    if (current_record_id_ >= MAX_RECORDS)
        return {};

    // Page in the EEPROM buffer is already verified, which is implied by
    // current_record_id_ being valid and the state being READY.
    const auto page = eeprom_.buffer();
    return {page.data() + RECORD_HEADER_SIZE, readRecordLength(page.data())};
}

std::span<std::uint8_t> Records::writeRecordBuffer()
{
    if (eeprom_.isBusy() || isBusy())
        return {};

    current_record_id_ = INVALID_RECORD_ID;
    const auto page = eeprom_.writeBuffer();
    return {page.data() + RECORD_HEADER_SIZE, page.size() - RECORD_HEADER_SIZE};
}

void Records::run(std::uint32_t current_time)
{
    if (State::IDLE == state_)
        return;
    if (state_ >= State::FIRST_ERROR_)
        return;

    // Only allow state transitions when the EEPROM is not busy.
    if (eeprom_.isBusy())
        return;

    while (true)
    {
        NextState<State> next_state{};
        switch (state_)
        {
        case State::UNINITIALIZED:
            toc_.reset();
            if (!eeprom_.resetPage())
            {
                logger().log<Logger::Level::ERROR, MODULE "Failed to reset EEPROM pages">();
                next_state.yieldTo(toState(Error::EEPROM_ERROR));
                break;
            }
            current_record_id_ = INVALID_RECORD_ID;
            sub_state_ = 0;
            next_state.yieldTo(State::INITIALIZING);
            break;

        case State::INITIALIZING:
            if (sub_state_ != eeprom_.page())
            {
                if (!eeprom_.readPage(static_cast<std::uint16_t>(sub_state_)))
                {
                    logger().log<Logger::Level::ERROR, MODULE "Failed to read P# %u">(sub_state_);
                    next_state.yieldTo(toState(Error::EEPROM_ERROR));
                    break;
                }
            }
            else
            {
                if (eeprom_.result() != driver::i2c::Cat24cx::Result::SUCCESS)
                {
                    logger().log<Logger::Level::ERROR, MODULE "Failed to read P# %u due %u">(
                        sub_state_, static_cast<std::uint32_t>(eeprom_.result()));

                    next_state.yieldTo(toState(Error::EEPROM_ERROR));
                    break;
                }
                const auto page = eeprom_.buffer();
                const auto record_id = isValidRecord(page);
                if (record_id != INVALID_RECORD_ID)
                {
                    const std::uint16_t epoch = readRecordEpoch(page.data());
                    const bool is_more_recent = INVALID_PAGE_ID == toc_[record_id].page_id ||
                        TocEntry::isNewer(epoch, toc_[record_id].epoch);
                    if (is_more_recent)
                        toc_[record_id] = {static_cast<PageId>(sub_state_), epoch};
                    logger().log<Logger::Level::TRACE, MODULE "Found P# %u, R# %u, E# %u">(sub_state_,
                        record_id, epoch);
                }
                else
                    logger().log<Logger::Level::TRACE, MODULE "Empty P# %u">(sub_state_);
                ++sub_state_;
                if (sub_state_ < eeprom_.pageCount())
                    next_state.continueTo(State::INITIALIZING);
                else
                {
                    logger().log<Logger::Level::TRACE, MODULE "Init done">();
                    sub_state_ = 0;
                    current_record_id_ = INVALID_RECORD_ID;
                    next_state.yieldTo(Logger::isEnabled(Logger::Level::TRACE) ? State::DUMP_TOC : State::IDLE);
                }
            }
            break;

        case State::DUMP_TOC:
            {
                sub_state_ = toc_.firstValidRecordId(sub_state_);
                if (decltype(toc_)::MAX_RECORDS != sub_state_)
                {
                    const auto & entry = toc_[sub_state_];
                    logger().log<Logger::Level::TRACE, MODULE "ToC R# %u: P# %u, E# %u">(
                        sub_state_, entry.page_id, entry.epoch);
                    ++sub_state_;
                    next_state.yieldTo(State::DUMP_TOC);
                }
                else
                {
                    sub_state_ = 0;
                    current_record_id_ = INVALID_RECORD_ID;
                    next_state.yieldTo(State::IDLE);
                }
            }
            break;

        case State::IDLE:
            // Wait for a new request
            break;

        case State::REQUEST_READING:
            if (current_record_id_ >= MAX_RECORDS)
            {
                next_state.yieldTo(toState(Error::ERR_BAD_RECORD_ID));
                break;
            }
            if (toc_[current_record_id_].page_id == INVALID_PAGE_ID)
            {
                next_state.yieldTo(toState(Error::NOT_FOUND));
                break;
            }
            {
                const auto page_id = toc_[current_record_id_].page_id;
                if (eeprom_.page() != page_id)
                {
                    if (!eeprom_.readPage(page_id))
                    {
                        logger().log<Logger::Level::ERROR, MODULE "Failed to read P# %u">(page_id);
                        next_state.yieldTo(toState(Error::EEPROM_ERROR));
                        break;
                    }
                }
            }
            next_state.yieldTo(State::READING);
            break;

        case State::READING:
            if (eeprom_.result() != driver::i2c::Cat24cx::Result::SUCCESS)
            {
                logger().log<Logger::Level::ERROR, MODULE "Failed to read P# %u due %u">(
                    eeprom_.page(), static_cast<std::uint32_t>(eeprom_.result()));
                next_state.yieldTo(toState(Error::EEPROM_ERROR));
                break;
            }
            {
                const auto page = eeprom_.buffer();
                const auto record_id = isValidRecord(page);
                if (record_id != current_record_id_)
                {
                    logger().log<Logger::Level::ERROR, MODULE "Invalid record %u on P# %u">(
                        current_record_id_, eeprom_.page());
                    current_record_id_ = INVALID_RECORD_ID;
                    next_state.yieldTo(toState(Error::NOT_FOUND));
                    break;
                }
                logger().log<Logger::Level::TRACE, MODULE "Read R# %u from P# %u">(
                    current_record_id_, eeprom_.page());
            }
            next_state.yieldTo(State::IDLE);
            break;

        case State::REQUEST_WRITING:
            if (current_record_id_ >= MAX_RECORDS)
            {
                next_state.yieldTo(toState(Error::ERR_BAD_RECORD_ID));
                break;
            }
            if (sub_state_ > (eeprom_.pageSize() - RECORD_HEADER_SIZE))
            {
                next_state.yieldTo(toState(Error::BAD_LENGTH));
                break;
            }
            // Update page header
            {
                auto page = eeprom_.writeBuffer();
                writeRecordId(page.data(), current_record_id_);
                writeRecordLength(page.data(), sub_state_);
                writeRecordEpoch(page.data(), toc_[current_record_id_].epoch + 1u);
                writeRecordCrc(page.data(), pageCrc(page, sub_state_));
            }
            sub_state_ = next_page_;
            next_state.yieldTo(State::SEARCHING_PAGE);
            break;

        case State::SEARCHING_PAGE:
            if (toc_.isPageTaken(next_page_))
            {
                next_page_ = incrementPage(eeprom_, next_page_);
                if (next_page_ == sub_state_)
                {
                    logger().log<Logger::Level::ERROR, MODULE "No free page found">();
                    next_state.yieldTo(toState(Error::NO_SPACE));
                    break;
                }
                next_state.yieldTo(State::SEARCHING_PAGE);
            }
            else
            {
                if (!eeprom_.writePage(next_page_))
                {
                    logger().log<Logger::Level::ERROR, MODULE "Failed to write P# %u">(next_page_);
                    next_state.yieldTo(toState(Error::EEPROM_ERROR));
                    break;
                }
                sub_state_ = 0;
                next_state.yieldTo(State::WRITING);
            }
            break;

        case State::WRITING:
            if (eeprom_.result() != driver::i2c::Cat24cx::Result::SUCCESS)
            {
                logger().log<Logger::Level::ERROR, MODULE "Failed to write P# %u due %u">(
                    eeprom_.page(), static_cast<std::uint32_t>(eeprom_.result()));
                next_state.yieldTo(toState(Error::EEPROM_ERROR));
                break;
            }
            // Store CRC of the page for later verification
            sub_state_ = readRecordCrc(eeprom_.buffer().data());
            if (!eeprom_.readPage(next_page_))
            {
                logger().log<Logger::Level::ERROR, MODULE "Failed to verify P# %u">(next_page_);
                next_state.yieldTo(toState(Error::EEPROM_ERROR));
                break;
            }
            next_state.yieldTo(State::VERIFYING);
            break;

        case State::VERIFYING:
            if (eeprom_.result() != driver::i2c::Cat24cx::Result::SUCCESS)
            {
                logger().log<Logger::Level::ERROR, MODULE "Failed to verify P# %u due %u">(
                    eeprom_.page(), static_cast<std::uint32_t>(eeprom_.result()));
                next_state.yieldTo(toState(Error::EEPROM_ERROR));
                break;
            }
            {
                const auto page = eeprom_.buffer();
                const auto record_id = isValidRecord(page);
                if (record_id != current_record_id_ || readRecordCrc(page.data()) != sub_state_)
                {
                    logger().log<Logger::Level::ERROR, MODULE "Invalid record %u written to P# %u">(
                        current_record_id_, eeprom_.page());
                    next_state.yieldTo(toState(Error::EEPROM_ERROR));
                    break;
                }
            }
            // Update TOC entry
            {
                auto & entry = toc_[current_record_id_];
                entry.page_id = next_page_;
                entry.epoch = entry.epoch + 1;
            }
            next_page_ = incrementPage(eeprom_, next_page_);
            logger().log<Logger::Level::TRACE, MODULE "Record %u written to P# %u">(
                current_record_id_, eeprom_.page());
            next_state.yieldTo(State::IDLE);
            break;

        case State::REQUEST_FORMATTING:
            toc_.reset();
            next_state.yieldTo(State::PREPARE_FORMATTING);
            break;

        case State::PREPARE_FORMATTING:
            {
                auto b = eeprom_.writeBuffer();
                std::memset(b.data(), 0xFFu, b.size());
            }
            sub_state_ = 0;
            next_state.yieldTo(State::FORMATTING);
            break;

        case State::FORMATTING:
            if (sub_state_ != eeprom_.page())
            {
                if (!eeprom_.writePage(static_cast<std::uint16_t>(sub_state_)))
                {
                    logger().log<Logger::Level::ERROR, MODULE "Failed to write P# %u">(sub_state_);
                    next_state.yieldTo(toState(Error::EEPROM_ERROR));
                    break;
                }
            }
            else
            {
                if (eeprom_.result() != driver::i2c::Cat24cx::Result::SUCCESS)
                {
                    logger().log<Logger::Level::ERROR, MODULE "Failed to write P# %u due %u">(
                        sub_state_, static_cast<std::uint32_t>(eeprom_.result()));
                    next_state.yieldTo(toState(Error::EEPROM_ERROR));
                    break;
                }
                ++sub_state_;
                if (sub_state_ < eeprom_.pageCount())
                    next_state.continueTo(State::FORMATTING);
                else
                {
                    logger().log<Logger::Level::TRACE, MODULE "Format done">();
                    sub_state_ = 0;
                    current_record_id_ = INVALID_RECORD_ID;
                    next_state.yieldTo(State::IDLE);
                }
            }

        default:
            // This covers mainly error states
            break;
        }

        // Handle transitions
        if (next_state.hasValue())
            state_ = next_state;
        if (!next_state.doContinue())
            break;
    }

    (void)current_time; // To avoid unused parameter warning
}