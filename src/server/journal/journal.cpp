#include <server/journal/journal.hpp>
#include <algorithm>
#include <bit>
#include <cerrno>
#include <fcntl.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <system_error>
#include <stdexcept>
#include <sys/file.h>
namespace exsim::server::journal {
namespace {
constexpr std::uint64_t kHeaderMagic = 0x455853494d4a4e4cull;  // "EXSIMJNL"
constexpr std::uint64_t kFooterMagic = 0x455853494d454e44ull;  // "EXSIMEND"
constexpr std::size_t kInstrumentBytes = 8 + 20 + 10 * 8;      // symbol, CME symbol, ten words
bool write_all(int fd, const unsigned char* p, std::size_t n) noexcept {
    while (n) {
        auto k = ::write(fd, p, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        p += k;
        n -= static_cast<std::size_t>(k);
    }
    return true;
}
void add(std::vector<unsigned char>& b, std::uint64_t v) {
    auto n = b.size();
    b.resize(n + 8);
    store64(b.data() + n, v);
}
std::optional<Command> decode_command(std::span<const unsigned char, 264> bytes) {
    std::size_t offset = 8;
    auto get = [&]() {
        auto v = load64(bytes.data() + offset);
        offset += 8;
        return v;
    };
    switch (static_cast<CommandType>(load64(bytes.data()))) {
        case CommandType::NewOrder: {
            NewOrder x;
            x.ts = static_cast<decltype(x.ts)>(get());
            x.instrument = static_cast<decltype(x.instrument)>(get());
            x.session = static_cast<decltype(x.session)>(get());
            x.owner = static_cast<decltype(x.owner)>(get());
            x.cl_ord_id = static_cast<decltype(x.cl_ord_id)>(get());
            x.side = static_cast<decltype(x.side)>(get());
            x.type = static_cast<decltype(x.type)>(get());
            x.tif = static_cast<decltype(x.tif)>(get());
            x.stp = static_cast<decltype(x.stp)>(get());
            x.post_only = static_cast<decltype(x.post_only)>(get());
            x.price = std::bit_cast<Price>(get());
            x.qty = static_cast<decltype(x.qty)>(get());
            return Command{x};
        }
        case CommandType::Cancel: {
            CancelOrder x;
            x.ts = static_cast<decltype(x.ts)>(get());
            x.session = static_cast<decltype(x.session)>(get());
            x.orig_cl_ord_id = static_cast<decltype(x.orig_cl_ord_id)>(get());
            x.cl_ord_id = static_cast<decltype(x.cl_ord_id)>(get());
            x.reduce_to_total_qty = static_cast<decltype(x.reduce_to_total_qty)>(get());
            return Command{x};
        }
        case CommandType::Replace: {
            ReplaceOrder x;
            x.ts = static_cast<decltype(x.ts)>(get());
            x.session = static_cast<decltype(x.session)>(get());
            x.orig_cl_ord_id = static_cast<decltype(x.orig_cl_ord_id)>(get());
            x.cl_ord_id = static_cast<decltype(x.cl_ord_id)>(get());
            x.price = std::bit_cast<Price>(get());
            x.qty = static_cast<decltype(x.qty)>(get());
            x.force_priority_loss = static_cast<decltype(x.force_priority_loss)>(get());
            return Command{x};
        }
        case CommandType::MassCancel: {
            MassCancel x;
            x.ts = static_cast<decltype(x.ts)>(get());
            x.session = static_cast<decltype(x.session)>(get());
            x.instrument = static_cast<decltype(x.instrument)>(get());
            x.cl_ord_id = static_cast<decltype(x.cl_ord_id)>(get());
            x.cancel_on_disconnect = static_cast<decltype(x.cancel_on_disconnect)>(get());
            return Command{x};
        }
        case CommandType::SetPhase: {
            SetPhase x;
            x.ts = static_cast<decltype(x.ts)>(get());
            x.instrument = static_cast<decltype(x.instrument)>(get());
            x.phase = static_cast<decltype(x.phase)>(get());
            return Command{x};
        }
    }
    return std::nullopt;
}
}  // namespace
JournalWriter::JournalWriter(const std::string& path, const JournalSetup& setup) {
    std::vector<unsigned char> header;
    add(header, kHeaderMagic);
    add(header, kSchema);
    add(header, setup.engine.max_instruments);
    add(header, setup.engine.max_orders);
    add(header, setup.engine.max_level_qty);
    add(header, setup.instruments.size());
    for (const auto& i : setup.instruments) {
        for (char c : i.symbol.chars) header.push_back(static_cast<unsigned char>(c));
        add(header, static_cast<std::uint64_t>(i.tick_size));
        add(header, i.lot_size);
        add(header, i.max_order_qty);
        add(header, static_cast<std::uint64_t>(i.min_price));
        add(header, static_cast<std::uint64_t>(i.max_price));
        add(header, static_cast<std::uint64_t>(i.reference_price));
        add(header, static_cast<unsigned>(i.initial_phase));
        add(header, static_cast<std::uint32_t>(i.cme_security_id));
        for (char c : i.cme_symbol) header.push_back(static_cast<unsigned char>(c));
        add(header, i.cme_maturity_date);
        add(header, i.cme_contract_size);
    }
    fd_ = ::open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    if (fd_ < 0) throw std::system_error(errno, std::generic_category(), "journal open");
    auto fail = [this](const char* what) {
        const int error = errno;
        ::close(fd_);
        fd_ = -1;
        throw std::system_error(error, std::generic_category(), what);
    };
    // Lock before truncating, so a second exchange given the same path cannot erase a live journal.
    if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) fail("journal is in use by another writer");
    if (::ftruncate(fd_, 0) != 0) fail("journal truncate");
    if (!write_all(fd_, header.data(), header.size())) fail("journal header");
}
JournalWriter::~JournalWriter() {
    if (fd_ >= 0) ::close(fd_);
}
// Explicit flush required: destructor cannot report I/O failures.
bool JournalWriter::flush() noexcept {
    if (failed_) return false;
    if (footer_) return true;
    unsigned char footer[16]{};
    store64(footer, kFooterMagic);
    store64(footer + 8, sequence_);
    if (!write_all(fd_, buffer_.data(), used_) || !write_all(fd_, footer, sizeof footer)) {
        failed_ = true;
        return false;
    }
    used_ = 0;
    footer_ = true;
    return true;
}
bool JournalWriter::append(const Command& c, std::uint64_t output) noexcept {
    if (failed_) return false;
    if (used_ + kMaxRecordBytes > buffer_.size() && !flush()) return false;
    if (footer_) {
        if (::lseek(fd_, -16, SEEK_CUR) < 0) {
            failed_ = true;
            return false;
        }
        footer_ = false;
    }
    auto* p = buffer_.data() + used_;
    store64(p, sequence_);
    store64(p + 16, static_cast<std::uint64_t>(c.type));
    std::size_t size = 8;
    visit_fields(c, [&](const Field& field) {
        store64(p + 16 + size, field.raw);
        size += 8;
    });
    store64(p + 8, size);
    store64(p + 16 + size, output);
    used_ += size + 24;
    ++sequence_;
    return true;
}
JournalReader::JournalReader(const std::string& path) : file_(std::fopen(path.c_str(), "rb")) {
    if (!file_) throw std::runtime_error(std::string("cannot open: ") + std::strerror(errno));
    // A killed exchange leaves a journal cut anywhere, so every short read is a truncation.
    auto read = [this](unsigned char* out, std::size_t n) {
        if (std::fread(out, 1, n, file_.get()) != n) throw std::runtime_error("truncated");
    };
    // Header: magic, schema, three engine limits, instrument count, instruments.
    unsigned char header[48];
    read(header, sizeof header);
    if (load64(header) != kHeaderMagic) throw std::runtime_error("not a journal");
    if (load64(header + 8) != kSchema)
        throw std::runtime_error("schema " + std::to_string(load64(header + 8)) + ", this build reads " +
                                 std::to_string(kSchema));
    setup_.engine.max_instruments = load64(header + 16);
    setup_.engine.max_orders = load64(header + 24);
    setup_.engine.max_level_qty = load64(header + 32);
    const auto count = load64(header + 40);
    for (std::uint64_t n = 0; n < count; ++n) {
        unsigned char bytes[kInstrumentBytes];
        read(bytes, sizeof bytes);
        const unsigned char* p = bytes;
        auto word = [&p] {
            const auto v = load64(p);
            p += 8;
            return v;
        };
        auto text = [&p](auto& chars) {
            for (auto& c : chars) c = static_cast<char>(*p++);
        };
        InstrumentConfig i;
        text(i.symbol.chars);
        i.tick_size = std::bit_cast<Price>(word());
        i.lot_size = static_cast<Quantity>(word());
        i.max_order_qty = static_cast<Quantity>(word());
        i.min_price = std::bit_cast<Price>(word());
        i.max_price = std::bit_cast<Price>(word());
        i.reference_price = std::bit_cast<Price>(word());
        i.initial_phase = static_cast<Phase>(word());
        i.cme_security_id = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(word()));
        text(i.cme_symbol);
        i.cme_maturity_date = static_cast<std::uint32_t>(word());
        i.cme_contract_size = static_cast<std::uint32_t>(word());
        setup_.instruments.push_back(i);
    }
    offset_ = sizeof header + count * kInstrumentBytes;
    // Footer: the checkpoint the last flush wrote. Without it the file was cut short.
    if (::fseeko(file_.get(), 0, SEEK_END) != 0) throw std::runtime_error("cannot read");
    const auto size = static_cast<std::uint64_t>(::ftello(file_.get()));
    if (size < offset_ + 16) throw std::runtime_error("truncated: no footer");
    tail_ = size - 16;
    unsigned char footer[16];
    if (::fseeko(file_.get(), static_cast<off_t>(tail_), SEEK_SET) != 0) throw std::runtime_error("cannot read");
    read(footer, sizeof footer);
    if (load64(footer) != kFooterMagic) throw std::runtime_error("truncated: no footer");
    count_ = load64(footer + 8);
    if (::fseeko(file_.get(), static_cast<off_t>(offset_), SEEK_SET) != 0) throw std::runtime_error("cannot read");
}
std::optional<JournalRecord> JournalReader::next() {
    if (offset_ >= tail_) {
        if (count_ != sequence_)
            throw std::runtime_error("footer counts " + std::to_string(count_) + " records, found " +
                                     std::to_string(sequence_));
        return std::nullopt;
    }
    auto fail = [this](const std::string& what) {
        return std::runtime_error(what + " in record " + std::to_string(sequence_) + " at byte " +
                                  std::to_string(offset_));
    };
    // Sequence, length, command, output digest.
    std::array<unsigned char, kMaxRecordBytes> record{};
    if (std::fread(record.data(), 1, 16, file_.get()) != 16) throw fail("truncated record");
    const auto length = load64(record.data() + 8);
    if (length > kMaxRecordBytes - 24) throw fail("bad length " + std::to_string(length));
    if (std::fread(record.data() + 16, 1, length + 8, file_.get()) != length + 8) throw fail("truncated record");
    if (load64(record.data()) != sequence_) throw fail("sequence number " + std::to_string(load64(record.data())));
    std::array<unsigned char, 264> payload{};
    std::copy_n(record.data() + 16, length, payload.begin());
    const auto command = decode_command(payload);
    if (!command) throw fail("unknown command type");
    offset_ += length + 24;
    ++sequence_;
    return JournalRecord{*command, load64(record.data() + 16 + length)};
}
}  // namespace exsim::server::journal
