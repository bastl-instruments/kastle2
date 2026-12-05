/*
 * Neo Trinity Controller flash configuration reader.
 * K2NT v1 is a little-endian, length-prefixed format stored at the start of
 * Kastle 2 USER_DATA. All strings are NUL-terminated in flash and referenced
 * directly through the RP2040 XIP mapping; no string-pool RAM is required.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include "common/config.hpp"
#include "NeoTrinityConfig.hpp"

namespace kastle2::neo_trinity {

constexpr uintptr_t kFlashConfigAddress = USER_DATA_SECTION_BEGIN;
constexpr size_t kFlashConfigReservedBytes = 64u * 1024u;
constexpr size_t kFlashConfigHeaderBytes = 16u;
constexpr uint16_t kFlashConfigFormatVersion = 1;
constexpr uint8_t kMaxFlashStringBytes = 127;

namespace flash_detail {

class Reader {
public:
    Reader(const uint8_t *data, size_t size) : data_(data), size_(size) {}

    bool U8(uint8_t &value) {
        if (remaining() < 1) return false;
        value = data_[offset_++];
        return true;
    }

    bool U16(uint16_t &value) {
        uint8_t lo, hi;
        if (!U8(lo) || !U8(hi)) return false;
        value = static_cast<uint16_t>(lo | (static_cast<uint16_t>(hi) << 8));
        return true;
    }

    bool U32(uint32_t &value) {
        uint8_t b0, b1, b2, b3;
        if (!U8(b0) || !U8(b1) || !U8(b2) || !U8(b3)) return false;
        value = static_cast<uint32_t>(b0) |
                (static_cast<uint32_t>(b1) << 8) |
                (static_cast<uint32_t>(b2) << 16) |
                (static_cast<uint32_t>(b3) << 24);
        return true;
    }

    bool String(const char *&value) {
        uint8_t length;
        if (!U8(length) || length > kMaxFlashStringBytes ||
            remaining() < static_cast<size_t>(length) + 1) return false;
        const char *candidate = reinterpret_cast<const char *>(data_ + offset_);
        if (candidate[length] != '\0' ||
            std::memchr(candidate, '\0', length) != nullptr) return false;
        value = candidate;
        offset_ += static_cast<size_t>(length) + 1;
        return true;
    }

    size_t remaining() const { return size_ - offset_; }
    bool finished() const { return offset_ == size_; }

private:
    const uint8_t *data_;
    size_t size_;
    size_t offset_ = 0;
};

inline uint32_t Crc32(const uint8_t *data, size_t size) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

inline bool ReadAssignment(Reader &reader, const PatchSettings &patch,
                           ParameterAssignment &assignment) {
    uint8_t kind;
    if (!reader.U8(kind) ||
        kind > static_cast<uint8_t>(ParameterKind::CV_QUANTIZER_SCALE) ||
        !reader.U8(assignment.device_index) ||
        !reader.U8(assignment.neo_channel) ||
        !reader.U8(assignment.base_cc) ||
        !reader.String(assignment.parameter_label) ||
        !reader.String(assignment.alias) ||
        !reader.String(assignment.comment)) return false;
    assignment.kind = static_cast<ParameterKind>(kind);
    return IsValidAssignment(patch, assignment);
}

inline bool ReadConfiguration(Reader &reader, ControlConfiguration &config) {
    uint8_t reserved;
    if (!reader.U8(config.patch.device_count) ||
        !reader.U8(config.patch.first_midi_channel) ||
        !reader.U8(config.page_count) ||
        !reader.U8(reserved)) return false;

    if (reserved != 0 || config.patch.device_count == 0 ||
        config.patch.device_count > kMaxDevices ||
        config.patch.first_midi_channel == 0 ||
        config.patch.first_midi_channel +
            config.patch.device_count * kChannelsPerDevice > 17 ||
        config.page_count == 0 || config.page_count > kMaxPages) return false;

    config.hardware.modulation_activity_threshold = 28;
    config.hardware.modulation_idle_timeout_ms = 2000;

    for (uint8_t p = 0; p < config.page_count; ++p) {
        ControlPage &page = config.pages[p];
        if (!reader.String(page.id) || !reader.String(page.name) ||
            !reader.String(page.alias) || !reader.String(page.comment) ||
            !reader.U8(page.led2_color.red) ||
            !reader.U8(page.led2_color.green) ||
            !reader.U8(page.led2_color.blue)) return false;
        if (page.id[0] == '\0' || page.name[0] == '\0') return false;

        for (uint8_t k = 0; k < kKnobCount; ++k) {
            KnobMacro &macro = page.knobs[k];
            if (!reader.String(macro.alias) || !reader.String(macro.comment) ||
                !reader.U8(macro.assignment_count) ||
                macro.assignment_count > kMaxAssignmentsPerKnob) return false;
            for (uint8_t a = 0; a < macro.assignment_count; ++a)
                if (!ReadAssignment(reader, config.patch, macro.assignments[a]))
                    return false;
        }
    }
    return reader.finished();
}

} // namespace flash_detail

/*
 * Header (16 bytes): "K2NT", uint16 version, uint16 header size,
 * uint32 payload size, uint32 CRC32(payload). All integers are little-endian.
 * Payload structure is documented in the browser binary generator.
 */
inline bool LoadFlashConfiguration(ControlConfiguration &destination) {
    const auto *base = reinterpret_cast<const uint8_t *>(kFlashConfigAddress);
    if (std::memcmp(base, "K2NT", 4) != 0) return false;

    flash_detail::Reader header(base + 4, kFlashConfigHeaderBytes - 4);
    uint16_t version, header_size;
    uint32_t payload_size, expected_crc;
    if (!header.U16(version) || !header.U16(header_size) ||
        !header.U32(payload_size) || !header.U32(expected_crc) ||
        version != kFlashConfigFormatVersion ||
        header_size != kFlashConfigHeaderBytes ||
        payload_size == 0 ||
        payload_size > kFlashConfigReservedBytes - kFlashConfigHeaderBytes)
        return false;

    const uint8_t *payload = base + kFlashConfigHeaderBytes;
    if (flash_detail::Crc32(payload, payload_size) != expected_crc) return false;

    ControlConfiguration parsed{};
    flash_detail::Reader reader(payload, payload_size);
    if (!flash_detail::ReadConfiguration(reader, parsed)) return false;
    destination = parsed;
    return true;
}

} // namespace kastle2::neo_trinity
