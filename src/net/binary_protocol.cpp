#include "net/binary_protocol.h"
#include "net/snapshot_codec.h"
#include "net/build_id.h"
#include "core/constants.h"

#include "game/map_object.h"
#include "game/terrain.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace binary {
namespace {

constexpr uint32_t kMagic = 0x524E4152;  // RNAR
constexpr size_t kHeaderSize = 12;

class BufferWriter {
  public:
    void WriteU8(uint8_t value) { bytes_.push_back(value); }
    void WriteBool(bool value) { WriteU8(value ? 1u : 0u); }
    void WriteCastleSkills(bool mastery, StatUpgrades stats) {
        WriteU8((mastery ? 1u : 0u) | (stats.health ? 2u : 0u) | (stats.mana ? 4u : 0u));
    }
    void WriteU16(uint16_t value) {
        bytes_.push_back(static_cast<uint8_t>(value & 0xFFu));
        bytes_.push_back(static_cast<uint8_t>((value >> 8u) & 0xFFu));
    }
    void WriteU32(uint32_t value) {
        bytes_.push_back(static_cast<uint8_t>(value & 0xFFu));
        bytes_.push_back(static_cast<uint8_t>((value >> 8u) & 0xFFu));
        bytes_.push_back(static_cast<uint8_t>((value >> 16u) & 0xFFu));
        bytes_.push_back(static_cast<uint8_t>((value >> 24u) & 0xFFu));
    }
    void WriteI32(int32_t value) { WriteU32(static_cast<uint32_t>(value)); }
    void WriteF32(float value) {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(uint32_t));
        WriteU32(bits);
    }
    void WriteString(const std::string& value) {
        const auto size = static_cast<uint16_t>(std::min<size_t>(value.size(), 65535));
        WriteU16(size);
        bytes_.insert(bytes_.end(), value.begin(), value.begin() + size);
    }
    void WriteBytes(const std::vector<uint8_t>& value) {
        WriteU32(static_cast<uint32_t>(value.size()));
        bytes_.insert(bytes_.end(), value.begin(), value.end());
    }

    const std::vector<uint8_t>& Bytes() const { return bytes_; }

  private:
    std::vector<uint8_t> bytes_;
};

class BufferReader {
  public:
    BufferReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool ReadU8(uint8_t& out) {
        if (offset_ + 1 > size_) return false;
        out = data_[offset_++];
        return true;
    }
    bool ReadCastleSkills(bool& mastery, StatUpgrades& stats) {
        uint8_t bits;
        if (!ReadU8(bits) || bits > 7) return false;
        mastery = (bits & 1u) != 0;
        stats = {(bits & 2u) != 0, (bits & 4u) != 0};
        return true;
    }
    bool ReadBool(bool& out) {
        uint8_t v = 0;
        if (!ReadU8(v)) return false;
        out = (v != 0u);
        return true;
    }
    bool ReadU16(uint16_t& out) {
        if (offset_ + 2 > size_) return false;
        out = static_cast<uint16_t>(data_[offset_]) | static_cast<uint16_t>(data_[offset_ + 1] << 8u);
        offset_ += 2;
        return true;
    }
    bool ReadU32(uint32_t& out) {
        if (offset_ + 4 > size_) return false;
        out = static_cast<uint32_t>(data_[offset_]) | static_cast<uint32_t>(data_[offset_ + 1] << 8u) |
              static_cast<uint32_t>(data_[offset_ + 2] << 16u) | static_cast<uint32_t>(data_[offset_ + 3] << 24u);
        offset_ += 4;
        return true;
    }
    bool ReadI32(int32_t& out) {
        uint32_t value = 0;
        if (!ReadU32(value)) return false;
        out = static_cast<int32_t>(value);
        return true;
    }
    bool ReadF32(float& out) {
        uint32_t bits = 0;
        if (!ReadU32(bits)) return false;
        std::memcpy(&out, &bits, sizeof(float));
        return std::isfinite(out);
    }
    bool ReadString(std::string& out) {
        uint16_t size = 0;
        if (!ReadU16(size)) return false;
        if (offset_ + size > this->size_) return false;
        out.assign(reinterpret_cast<const char*>(data_ + offset_), size);
        offset_ += size;
        return true;
    }
    bool ReadBytes(std::vector<uint8_t>& out) {
        uint32_t size = 0;
        if (!ReadU32(size)) return false;
        if (offset_ + size > this->size_) return false;
        out.assign(data_ + offset_, data_ + offset_ + size);
        offset_ += size;
        return true;
    }

    bool End() const { return offset_ == size_; }

  private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t offset_ = 0;
};

std::vector<uint8_t> MakePacket(PacketType type, const std::vector<uint8_t>& payload) {
    BufferWriter writer;
    writer.WriteU32(kMagic);
    writer.WriteU16(kProtocolVersion);
    writer.WriteU8(static_cast<uint8_t>(type));
    writer.WriteU8(0);  // flags
    writer.WriteU32(static_cast<uint32_t>(payload.size()));
    std::vector<uint8_t> packet = writer.Bytes();
    packet.insert(packet.end(), payload.begin(), payload.end());
    return packet;
}

}  // namespace

std::vector<uint8_t> EncodeSessionPacket(SessionMessage message) {
    BufferWriter payload;
    payload.WriteU8(static_cast<uint8_t>(message.code));
    payload.WriteI32(message.match_id);
    payload.WriteI32(message.snapshot_id);
    return MakePacket(PacketType::Session, payload.Bytes());
}

std::optional<SessionMessage> DecodeSessionPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    SessionMessage message{};
    uint8_t code;
    if (!reader.ReadU8(code) || code > static_cast<uint8_t>(SessionCode::ServerClosing) ||
        !reader.ReadI32(message.match_id) || !reader.ReadI32(message.snapshot_id) || !reader.End())
        return std::nullopt;
    message.code = static_cast<SessionCode>(code);
    return message;
}

std::vector<uint8_t> EncodeJoinPacket(const std::string& name, uint64_t lobby_id) {
    BufferWriter payload;
    payload.WriteString(name);
    payload.WriteString(OganBuildId());
    payload.WriteU32(static_cast<uint32_t>(lobby_id));
    payload.WriteU32(static_cast<uint32_t>(lobby_id >> 32));
    return MakePacket(PacketType::Join, payload.Bytes());
}

std::optional<JoinRequest> DecodeJoinPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    JoinRequest out;
    uint32_t low, high;
    if (!reader.ReadString(out.name) || !reader.ReadString(out.build) ||
        !reader.ReadU32(low) || !reader.ReadU32(high) || !reader.End()) return std::nullopt;
    out.lobby_id = (uint64_t(high) << 32) | low;
    return out;
}

std::vector<uint8_t> EncodeJoinAckPacket(int player_id) {
    BufferWriter payload;
    payload.WriteI32(player_id);
    return MakePacket(PacketType::JoinAck, payload.Bytes());
}

std::optional<int> DecodeJoinAckPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    int32_t player_id = -1;
    if (!reader.ReadI32(player_id) || !reader.End()) return std::nullopt;
    return static_cast<int>(player_id);
}

std::vector<uint8_t> EncodeClientMovePacket(const ClientMoveMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.match_id);
    payload.WriteI32(message.player_id);
    payload.WriteI32(message.seq);
    payload.WriteI32(message.tick);
    payload.WriteI32(message.held_since_seq);
    payload.WriteI32(message.last_received_snapshot_id);
    payload.WriteF32(message.move_x);
    payload.WriteF32(message.move_y);
    payload.WriteF32(message.aim_x);
    payload.WriteF32(message.aim_y);
    return MakePacket(PacketType::ClientMove, payload.Bytes());
}

std::optional<ClientMoveMessage> DecodeClientMovePayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    ClientMoveMessage out;
    if (!reader.ReadI32(out.match_id) || !reader.ReadI32(out.player_id) || !reader.ReadI32(out.seq) || !reader.ReadI32(out.tick) ||
        !reader.ReadI32(out.held_since_seq) ||
        !reader.ReadI32(out.last_received_snapshot_id) || !reader.ReadF32(out.move_x) ||
        !reader.ReadF32(out.move_y) || !reader.ReadF32(out.aim_x) || !reader.ReadF32(out.aim_y) || !reader.End()) {
        return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeClientActionPacket(const ClientActionMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.match_id);
    payload.WriteI32(message.player_id);
    payload.WriteI32(message.seq);
    payload.WriteI32(message.last_received_snapshot_id);
    payload.WriteBool(message.primary_pressed);
    payload.WriteBool(message.primary_held);
    payload.WriteBool(message.cancel_primary);
    payload.WriteF32(message.aim_x);
    payload.WriteF32(message.aim_y);
    payload.WriteCastleSkills(message.weapon_mastery, message.stat_upgrades);
    payload.WriteBool(message.grappling_pressed);
    payload.WriteI32(message.request_rune_type);
    payload.WriteString(message.request_item_id);
    payload.WriteBool(message.inventory_open);
    payload.WriteBool(message.has_inventory_layout_sync);
    payload.WriteI32(message.selected_rune_slot);
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.rune_slots.size(), 65535)));
    for (size_t i = 0; i < message.rune_slots.size() && i < 65535; ++i) {
        payload.WriteI32(message.rune_slots[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.item_slots.size(), 65535)));
    for (size_t i = 0; i < message.item_slots.size() && i < 65535; ++i) {
        payload.WriteString(message.item_slots[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.item_slot_counts.size(), 65535)));
    for (size_t i = 0; i < message.item_slot_counts.size() && i < 65535; ++i) {
        payload.WriteI32(message.item_slot_counts[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.item_slot_cooldown_remaining.size(), 65535)));
    for (size_t i = 0; i < message.item_slot_cooldown_remaining.size() && i < 65535; ++i) {
        payload.WriteF32(message.item_slot_cooldown_remaining[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.item_slot_cooldown_total.size(), 65535)));
    for (size_t i = 0; i < message.item_slot_cooldown_total.size() && i < 65535; ++i) {
        payload.WriteF32(message.item_slot_cooldown_total[i]);
    }
    payload.WriteBool(message.request_world_drop);
    payload.WriteI32(message.world_drop_slot_family);
    payload.WriteI32(message.world_drop_slot_index);
    payload.WriteBool(message.world_drop_single_instance);
    return MakePacket(PacketType::ClientAction, payload.Bytes());
}

std::optional<ClientActionMessage> DecodeClientActionPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    ClientActionMessage out;
    if (!reader.ReadI32(out.match_id) || !reader.ReadI32(out.player_id) || !reader.ReadI32(out.seq) || !reader.ReadI32(out.last_received_snapshot_id) ||
        !reader.ReadBool(out.primary_pressed) ||
        !reader.ReadBool(out.primary_held) ||
        !reader.ReadBool(out.cancel_primary) ||
        !reader.ReadF32(out.aim_x) ||
        !reader.ReadF32(out.aim_y) ||
        !reader.ReadCastleSkills(out.weapon_mastery, out.stat_upgrades) || !reader.ReadBool(out.grappling_pressed) ||
        !reader.ReadI32(out.request_rune_type) || !reader.ReadString(out.request_item_id) ||
        !reader.ReadBool(out.inventory_open) || !reader.ReadBool(out.has_inventory_layout_sync) ||
        !reader.ReadI32(out.selected_rune_slot)) {
        return std::nullopt;
    }

    uint16_t count = 0;
    if (!reader.ReadU16(count) || count > 256) return std::nullopt;
    out.rune_slots.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        int32_t value = 0;
        if (!reader.ReadI32(value)) return std::nullopt;
        out.rune_slots.push_back(value);
    }
    if (!reader.ReadU16(count) || count > 256) return std::nullopt;
    out.item_slots.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        std::string value;
        if (!reader.ReadString(value)) return std::nullopt;
        out.item_slots.push_back(value);
    }
    if (!reader.ReadU16(count) || count > 256) return std::nullopt;
    out.item_slot_counts.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        int32_t value = 0;
        if (!reader.ReadI32(value)) return std::nullopt;
        out.item_slot_counts.push_back(value);
    }
    if (!reader.ReadU16(count) || count > 256) return std::nullopt;
    out.item_slot_cooldown_remaining.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        float value = 0.0f;
        if (!reader.ReadF32(value)) return std::nullopt;
        out.item_slot_cooldown_remaining.push_back(value);
    }
    if (!reader.ReadU16(count) || count > 256) return std::nullopt;
    out.item_slot_cooldown_total.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        float value = 0.0f;
        if (!reader.ReadF32(value)) return std::nullopt;
        out.item_slot_cooldown_total.push_back(value);
    }
    if (!reader.ReadBool(out.request_world_drop) || !reader.ReadI32(out.world_drop_slot_family) ||
        !reader.ReadI32(out.world_drop_slot_index) || !reader.ReadBool(out.world_drop_single_instance)) {
        return std::nullopt;
    }
    if (!reader.End()) {
        return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeChatSubmitPacket(const ChatSubmitMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.sender_player_id);
    payload.WriteI32(static_cast<int>(message.channel));
    payload.WriteI32(message.target_player_id);
    payload.WriteString(message.text);
    return MakePacket(PacketType::ChatSubmit, payload.Bytes());
}

std::optional<ChatSubmitMessage> DecodeChatSubmitPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    ChatSubmitMessage out;
    int32_t channel = 0;
    if (!reader.ReadI32(out.sender_player_id) || !reader.ReadI32(channel) || !reader.ReadI32(out.target_player_id) ||
        !reader.ReadString(out.text) || !reader.End()) {
        return std::nullopt;
    }
    out.channel = static_cast<ChatChannel>(channel);
    return out;
}

std::vector<uint8_t> EncodeConsoleMessagePacket(const ConsoleMessageNet& message) {
    BufferWriter payload;
    payload.WriteF32(message.message.lifetime_seconds);
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.message.spans.size(), 65535)));
    for (size_t i = 0; i < message.message.spans.size() && i < 65535; ++i) {
        const auto& span = message.message.spans[i];
        payload.WriteString(span.text);
        payload.WriteU8(span.r);
        payload.WriteU8(span.g);
        payload.WriteU8(span.b);
        payload.WriteU8(span.a);
    }
    return MakePacket(PacketType::ConsoleMessage, payload.Bytes());
}

std::optional<ConsoleMessageNet> DecodeConsoleMessagePayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    ConsoleMessageNet out;
    if (!reader.ReadF32(out.message.lifetime_seconds)) {
        return std::nullopt;
    }
    uint16_t count = 0;
    if (!reader.ReadU16(count)) {
        return std::nullopt;
    }
    out.message.spans.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        ConsoleTextSpanMessage span;
        if (!reader.ReadString(span.text) || !reader.ReadU8(span.r) || !reader.ReadU8(span.g) ||
            !reader.ReadU8(span.b) || !reader.ReadU8(span.a)) {
            return std::nullopt;
        }
        out.message.spans.push_back(std::move(span));
    }
    if (!reader.End()) {
        return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeFireSpiritLaunchPacket(const FireSpiritLaunchMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.spirit_id);
    payload.WriteI32(message.flower_object_id);
    payload.WriteI32(message.owner_player_id);
    payload.WriteI32(message.owner_team);
    payload.WriteF32(message.launch_world_x);
    payload.WriteF32(message.launch_world_y);
    payload.WriteF32(message.impact_world_x);
    payload.WriteF32(message.impact_world_y);
    payload.WriteF32(message.launch_time_seconds);
    payload.WriteF32(message.travel_duration_seconds);
    payload.WriteF32(message.peak_height);
    return MakePacket(PacketType::FireSpiritLaunch, payload.Bytes());
}

std::optional<FireSpiritLaunchMessage> DecodeFireSpiritLaunchPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    FireSpiritLaunchMessage out;
    if (!reader.ReadI32(out.spirit_id) || !reader.ReadI32(out.flower_object_id) ||
        !reader.ReadI32(out.owner_player_id) || !reader.ReadI32(out.owner_team) ||
        !reader.ReadF32(out.launch_world_x) || !reader.ReadF32(out.launch_world_y) ||
        !reader.ReadF32(out.impact_world_x) || !reader.ReadF32(out.impact_world_y) ||
        !reader.ReadF32(out.launch_time_seconds) || !reader.ReadF32(out.travel_duration_seconds) ||
        !reader.ReadF32(out.peak_height) || !reader.End()) {
        return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeFireWaveStartPacket(const FireWaveStartMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.source_spirit_id);
    payload.WriteI32(message.owner_player_id);
    payload.WriteI32(message.owner_team);
    payload.WriteF32(message.origin_world_x);
    payload.WriteF32(message.origin_world_y);
    payload.WriteF32(message.start_time_seconds);
    payload.WriteF32(message.duration_seconds);
    payload.WriteF32(message.range_world);
    // Keep ordinary Fire Flower impacts byte-for-byte unchanged.
    if (message.teleport) {
        payload.WriteF32(message.teleport->from_x);
        payload.WriteF32(message.teleport->from_y);
        payload.WriteF32(message.teleport->duration_seconds);
    }
    return MakePacket(PacketType::FireWaveStart, payload.Bytes());
}

std::optional<FireWaveStartMessage> DecodeFireWaveStartPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    FireWaveStartMessage out;
    if (!reader.ReadI32(out.source_spirit_id) || !reader.ReadI32(out.owner_player_id) ||
        !reader.ReadI32(out.owner_team) || !reader.ReadF32(out.origin_world_x) ||
        !reader.ReadF32(out.origin_world_y) || !reader.ReadF32(out.start_time_seconds) ||
        !reader.ReadF32(out.duration_seconds) || !reader.ReadF32(out.range_world)) {
        return std::nullopt;
    }
    if (!reader.End()) {
        auto& lead = out.teleport.emplace();
        if (!reader.ReadF32(lead.from_x) || !reader.ReadF32(lead.from_y) ||
            !reader.ReadF32(lead.duration_seconds) || !reader.End() ||
            !std::isfinite(lead.from_x) || !std::isfinite(lead.from_y) ||
            !std::isfinite(lead.duration_seconds) || lead.duration_seconds <= 0.0f ||
            !std::isfinite(out.origin_world_x) || !std::isfinite(out.origin_world_y) ||
            !std::isfinite(out.start_time_seconds)) return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeArcanePuffPacket(const ArcanePuffMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.cell_x);
    payload.WriteI32(message.cell_y);
    payload.WriteF32(message.start_time_seconds);
    return MakePacket(PacketType::ArcanePuff, payload.Bytes());
}

std::optional<ArcanePuffMessage> DecodeArcanePuffPayload(const uint8_t* payload, size_t payload_size) {
    BufferReader reader(payload, payload_size);
    ArcanePuffMessage out;
    if (!reader.ReadI32(out.cell_x) || !reader.ReadI32(out.cell_y) || !reader.ReadF32(out.start_time_seconds) ||
        !reader.End() || out.cell_x < 0 || out.cell_y < 0 || !std::isfinite(out.start_time_seconds)) return std::nullopt;
    return out;
}

std::vector<uint8_t> EncodeSnapshotPacket(const ServerSnapshotMessage& message, int viewer_team) {
    BufferWriter payload;
    payload.WriteI32(message.match_id);
    payload.WriteI32(message.server_tick);
    payload.WriteI32(message.snapshot_id);
    payload.WriteI32(message.base_snapshot_id);
    payload.WriteBool(message.is_delta);
    payload.WriteF32(message.simulation_time_seconds);
    payload.WriteF32(message.time_remaining);
    payload.WriteBool(message.zone_enabled);
    payload.WriteF32(message.shrink_tiles_per_second);
    payload.WriteF32(message.min_arena_radius_tiles);
    payload.WriteF32(message.arena_radius_tiles);
    payload.WriteF32(message.arena_radius_world);
    payload.WriteF32(message.arena_center_world_x);
    payload.WriteF32(message.arena_center_world_y);
    payload.WriteU16(message.start_countdown_ticks);
    payload.WriteBool(message.match_running);
    payload.WriteBool(message.match_finished);
    payload.WriteI32(message.red_team_kills);
    payload.WriteI32(message.blue_team_kills);
    const auto field_count = static_cast<uint16_t>(std::min<size_t>(message.healing_fields.size(), 65535));
    payload.WriteU16(field_count);
    for (size_t i = 0; i < field_count; ++i) {
        const auto& cast = message.healing_fields[i];
        payload.WriteI32(cast.id);
        payload.WriteI32(cast.team);
        payload.WriteF32(cast.center.x);
        payload.WriteF32(cast.center.y);
        payload.WriteBool(cast.descending);
        payload.WriteF32(cast.start_seconds);
    }
    const auto breach_count = static_cast<uint16_t>(std::min<size_t>(message.breaches.size(), 65535));
    payload.WriteU16(breach_count);
    for (size_t i = 0; i < breach_count; ++i) {
        const auto& cast = message.breaches[i];
        payload.WriteI32(cast.id);
        payload.WriteI32(cast.earth.x);
        payload.WriteI32(cast.earth.y);
        payload.WriteU8(static_cast<uint8_t>(cast.direction));
        payload.WriteF32(cast.age);
        payload.WriteF32(cast.contact_age);
        payload.WriteF32(cast.end_age);
        payload.WriteF32(cast.stop_distance);
        if (cast.contact_age >= 0) {
            payload.WriteU8(static_cast<uint8_t>(cast.target));
            payload.WriteI32(cast.target_id);
            payload.WriteU8(static_cast<uint8_t>(cast.damage));
        }
    }
    const auto orb_count = static_cast<uint16_t>(std::min<size_t>(message.staff_orbs.size(), 65535));
    payload.WriteU16(orb_count);
    for (size_t i = 0; i < orb_count; ++i) {
        const auto& orb = message.staff_orbs[i];
        payload.WriteI32(orb.id);
        payload.WriteI32(orb.owner_player_id);
        payload.WriteU8(static_cast<uint8_t>(orb.team));
        payload.WriteU8(static_cast<uint8_t>(orb.element));
        payload.WriteF32(orb.origin.x);
        payload.WriteF32(orb.origin.y);
        payload.WriteF32(orb.direction.x);
        payload.WriteF32(orb.direction.y);
        payload.WriteF32(orb.age);
        payload.WriteU8(static_cast<uint8_t>(orb.impact));
        if (orb.impact != StaffOrb::Impact::Flying) {
            payload.WriteF32(orb.impact_age);
            payload.WriteI32(orb.target_id);
        }
        if (orb.impact == StaffOrb::Impact::Blink) {
            payload.WriteF32(orb.departure.x);
            payload.WriteF32(orb.departure.y);
            payload.WriteF32(orb.landing.x);
            payload.WriteF32(orb.landing.y);
        }
    }
    const auto band_count = static_cast<uint16_t>(std::min<size_t>(message.rolling_bands.size(), 65535));
    payload.WriteU16(band_count);
    for (size_t i = 0; i < band_count; ++i) {
        const auto& band = message.rolling_bands[i];
        payload.WriteI32(band.id);
        payload.WriteI32(band.start.x);
        payload.WriteI32(band.start.y);
        payload.WriteU8(static_cast<uint8_t>(band.team));
        payload.WriteU8(static_cast<uint8_t>(band.direction));
        payload.WriteU8(static_cast<uint8_t>(band.tiles));
        payload.WriteF32(band.start_seconds);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.kill_timeline.size(), 65535)));
    for (size_t i = 0; i < message.kill_timeline.size() && i < 65535; ++i) {
        payload.WriteF32(message.kill_timeline[i].elapsed_seconds);
        payload.WriteI32(message.kill_timeline[i].red_team_kills);
        payload.WriteI32(message.kill_timeline[i].blue_team_kills);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.players.size(), 65535)));
    for (size_t i = 0; i < message.players.size() && i < 65535; ++i) {
        const auto& player = message.players[i];
        payload.WriteI32(player.id);
        payload.WriteI32(player.team);
        const bool hidden = player.opponent_opacity == 0 && player.team != viewer_team;
        const Vector2 position{player.pos_x, player.pos_y};
        const Vector2 point = hidden ? GrassRustleAnchor(position) : position;
        payload.WriteF32(point.x);
        payload.WriteF32(point.y);
        payload.WriteF32(hidden ? 0.f : player.vel_x);
        payload.WriteF32(hidden ? 0.f : player.vel_y);
        payload.WriteU8(hidden ? 0 : player.knockback_ticks);
        if (!hidden && player.knockback_ticks) {
            payload.WriteF32(player.knockback_x);
            payload.WriteF32(player.knockback_y);
        }
        payload.WriteF32(player.aim_dir_x);
        payload.WriteF32(player.aim_dir_y);
        if (message.is_delta) payload.WriteBool(player.frame_only);
        if (message.is_delta && player.frame_only) {
            payload.WriteI32(player.facing);
            payload.WriteI32(player.action_state);
            payload.WriteF32(player.mana);
            payload.WriteF32(player.melee_active_remaining);
            payload.WriteF32(player.melee_cooldown_remaining);
            payload.WriteF32(player.mastery_charge_seconds);
            payload.WriteF32(player.mastery_cooldown_remaining);
            payload.WriteF32(player.grappling_cooldown_remaining);
            payload.WriteI32(player.last_processed_move_seq);
            continue;
        }
        payload.WriteI32(player.hp);
        payload.WriteI32(player.kills);
        payload.WriteI32(player.deaths);
        payload.WriteI32(player.assists);
        payload.WriteF32(player.castle_energy);
        payload.WriteBool(player.alive);
        payload.WriteBool(player.riding_band);
        payload.WriteU8(player.opponent_opacity);
        payload.WriteI32(player.facing);
        payload.WriteI32(player.action_state);
        const auto& swing = player.last_swing;
        const bool recent = !hidden && swing.start_seconds >= 0.f &&
                            message.simulation_time_seconds - swing.start_seconds <= .6f;
        payload.WriteBool(recent);
        if (recent) {
            payload.WriteF32(swing.start_seconds);
            payload.WriteF32(swing.aim_x);
            payload.WriteF32(swing.aim_y);
            payload.WriteU8(static_cast<uint8_t>(swing.mastery));
            payload.WriteString(swing.weapon);
        }
        payload.WriteF32(player.melee_active_remaining);
        payload.WriteF32(player.melee_cooldown_remaining);
        payload.WriteCastleSkills(player.weapon_mastery, player.stat_upgrades);
        payload.WriteF32(player.mastery_charge_seconds);
        payload.WriteF32(player.mastery_cooldown_remaining);
        payload.WriteF32(player.mastery_cooldown_total);
        payload.WriteU8(static_cast<uint8_t>(player.mastery_strike));
        if (player.mastery_strike == MasteryAction::SwordDash) {
            payload.WriteF32(player.dash_start_x);
            payload.WriteF32(player.dash_start_y);
            payload.WriteF32(player.dash_end_x);
            payload.WriteF32(player.dash_end_y);
        }
        payload.WriteI32(player.last_inventory_sync_seq);
        payload.WriteBool(player.rune_placing_mode);
        payload.WriteI32(player.selected_rune_slot);
        payload.WriteI32(player.selected_rune_type);
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.rune_slots.size(), 65535)));
        for (size_t j = 0; j < player.rune_slots.size() && j < 65535; ++j) {
            payload.WriteI32(player.rune_slots[j]);
        }
        payload.WriteF32(player.mana);
        payload.WriteF32(player.max_mana);
        payload.WriteF32(player.grappling_cooldown_remaining);
        payload.WriteF32(player.grappling_cooldown_total);
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.rune_cooldown_remaining.size(), 65535)));
        for (size_t j = 0; j < player.rune_cooldown_remaining.size() && j < 65535; ++j) {
            payload.WriteF32(player.rune_cooldown_remaining[j]);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.rune_cooldown_total.size(), 65535)));
        for (size_t j = 0; j < player.rune_cooldown_total.size() && j < 65535; ++j) {
            payload.WriteF32(player.rune_cooldown_total[j]);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.rune_charge_counts.size(), 65535)));
        for (size_t j = 0; j < player.rune_charge_counts.size() && j < 65535; ++j) {
            payload.WriteI32(player.rune_charge_counts[j]);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.status_effects.size(), 65535)));
        for (size_t j = 0; j < player.status_effects.size() && j < 65535; ++j) {
            payload.WriteI32(player.status_effects[j].type);
            payload.WriteF32(player.status_effects[j].remaining_seconds);
            payload.WriteF32(player.status_effects[j].total_seconds);
            payload.WriteF32(player.status_effects[j].magnitude_per_second);
            payload.WriteBool(player.status_effects[j].visible);
            payload.WriteBool(player.status_effects[j].is_buff);
            payload.WriteI32(player.status_effects[j].source_id);
            payload.WriteF32(player.status_effects[j].progress);
            payload.WriteF32(player.status_effects[j].source_elapsed_seconds);
            payload.WriteF32(player.status_effects[j].burn_duration_seconds);
            payload.WriteF32(player.status_effects[j].movement_speed_multiplier);
            payload.WriteBool(player.status_effects[j].source_active);
            payload.WriteI32(player.status_effects[j].origin_source_id);
            payload.WriteI32(player.status_effects[j].source_owner_player_id);
            payload.WriteString(player.status_effects[j].composite_effect_id);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.item_slots.size(), 65535)));
        for (size_t j = 0; j < player.item_slots.size() && j < 65535; ++j) {
            payload.WriteString(player.item_slots[j]);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.item_slot_counts.size(), 65535)));
        for (size_t j = 0; j < player.item_slot_counts.size() && j < 65535; ++j) {
            payload.WriteI32(player.item_slot_counts[j]);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.item_slot_cooldown_remaining.size(), 65535)));
        for (size_t j = 0; j < player.item_slot_cooldown_remaining.size() && j < 65535; ++j) {
            payload.WriteF32(player.item_slot_cooldown_remaining[j]);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.item_slot_cooldown_total.size(), 65535)));
        for (size_t j = 0; j < player.item_slot_cooldown_total.size() && j < 65535; ++j) {
            payload.WriteF32(player.item_slot_cooldown_total[j]);
        }
        payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(player.weapon_slots.size(), 65535)));
        for (size_t j = 0; j < player.weapon_slots.size() && j < 65535; ++j) {
            payload.WriteString(player.weapon_slots[j]);
        }
        payload.WriteBool(player.awaiting_respawn);
        payload.WriteF32(player.respawn_remaining);
        payload.WriteI32(player.last_processed_move_seq);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.runes.size(), 65535)));
    for (size_t i = 0; i < message.runes.size() && i < 65535; ++i) {
        const auto& rune = message.runes[i];
        payload.WriteI32(rune.id);
        payload.WriteI32(rune.owner_player_id);
        payload.WriteI32(rune.owner_team);
        payload.WriteI32(rune.x);
        payload.WriteI32(rune.y);
        payload.WriteI32(rune.rune_type);
        payload.WriteI32(rune.placement_order);
        payload.WriteBool(rune.active);
        payload.WriteBool(rune.volatile_cast);
        payload.WriteF32(rune.activation_total_seconds);
        payload.WriteF32(rune.activation_remaining_seconds);
        payload.WriteBool(rune.creates_influence_zone);
        payload.WriteI32(rune.earth_trap_state);
        payload.WriteF32(rune.earth_state_time);
        payload.WriteF32(rune.earth_state_duration);
        payload.WriteBool(rune.earth_roots_spawned);
        payload.WriteI32(rune.earth_roots_group_id);
        payload.WriteI32(rune.fire_storm_original_owner_player_id);
        payload.WriteI32(rune.fire_storm_original_owner_team);
        payload.WriteI32(rune.fire_storm_original_rune_type);
        payload.WriteBool(rune.fire_storm_temporary);
        payload.WriteBool(rune.fire_storm_source_rune);
        payload.WriteF32(rune.fire_storm_remaining_seconds);
        payload.WriteI32(rune.fire_storm_visual_state);
        payload.WriteF32(rune.fire_storm_visual_state_time);
        payload.WriteF32(rune.fire_storm_visual_state_duration);
        payload.WriteBool(rune.fire_storm_revert_after_death);
        payload.WriteBool(rune.fire_storm_pending_removal);
        payload.WriteBool(rune.castle_charging);
        payload.WriteI32(rune.castle_id);
        payload.WriteF32(rune.castle_charge_elapsed_seconds);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.projectiles.size(), 65535)));
    for (size_t i = 0; i < message.projectiles.size() && i < 65535; ++i) {
        const auto& projectile = message.projectiles[i];
        payload.WriteI32(projectile.id);
        payload.WriteI32(projectile.owner_player_id);
        payload.WriteI32(projectile.owner_team);
        payload.WriteF32(projectile.pos_x);
        payload.WriteF32(projectile.pos_y);
        payload.WriteF32(projectile.vel_x);
        payload.WriteF32(projectile.vel_y);
        payload.WriteF32(projectile.radius);
        payload.WriteI32(projectile.damage);
        payload.WriteString(projectile.animation_key);
        payload.WriteBool(projectile.emitter_enabled);
        payload.WriteI32(projectile.emitter_emit_every_frames);
        payload.WriteI32(projectile.emitter_frame_counter);
        payload.WriteBool(projectile.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.fire_spirits.size(), 65535)));
    for (size_t i = 0; i < message.fire_spirits.size() && i < 65535; ++i) {
        const auto& spirit = message.fire_spirits[i];
        payload.WriteI32(spirit.id);
        payload.WriteI32(spirit.flower_object_id);
        payload.WriteI32(spirit.owner_player_id);
        payload.WriteI32(spirit.owner_team);
        payload.WriteI32(spirit.state);
        payload.WriteF32(spirit.pos_x);
        payload.WriteF32(spirit.pos_y);
        payload.WriteF32(spirit.vel_x);
        payload.WriteF32(spirit.vel_y);
        payload.WriteF32(spirit.target_world_x);
        payload.WriteF32(spirit.target_world_y);
        payload.WriteI32(spirit.spawn_order);
        payload.WriteF32(spirit.age_seconds);
        payload.WriteF32(spirit.launch_world_x);
        payload.WriteF32(spirit.launch_world_y);
        payload.WriteF32(spirit.impact_world_x);
        payload.WriteF32(spirit.impact_world_y);
        payload.WriteF32(spirit.launch_time_seconds);
        payload.WriteF32(spirit.impact_time_seconds);
        payload.WriteF32(spirit.travel_duration_seconds);
        payload.WriteF32(spirit.peak_height);
        payload.WriteF32(spirit.projectile_animation_time);
        payload.WriteBool(spirit.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.fire_wave_segments.size(), 65535)));
    for (size_t i = 0; i < message.fire_wave_segments.size() && i < 65535; ++i) {
        const auto& segment = message.fire_wave_segments[i];
        payload.WriteI32(segment.id);
        payload.WriteI32(segment.source_spirit_id);
        payload.WriteI32(segment.owner_player_id);
        payload.WriteI32(segment.owner_team);
        payload.WriteI32(segment.segment_index);
        payload.WriteF32(segment.origin_world_x);
        payload.WriteF32(segment.origin_world_y);
        payload.WriteF32(segment.direction_radians);
        payload.WriteF32(segment.start_time_seconds);
        payload.WriteF32(segment.duration_seconds);
        payload.WriteF32(segment.range_world);
        payload.WriteBool(segment.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.embers_tile_modifiers.size(), 65535)));
    for (size_t i = 0; i < message.embers_tile_modifiers.size() && i < 65535; ++i) {
        const auto& modifier = message.embers_tile_modifiers[i];
        payload.WriteI32(modifier.id);
        payload.WriteI32(modifier.source_spirit_id);
        payload.WriteI32(modifier.owner_player_id);
        payload.WriteI32(modifier.owner_team);
        payload.WriteI32(modifier.cell_x);
        payload.WriteI32(modifier.cell_y);
        payload.WriteF32(modifier.remaining_seconds);
        payload.WriteF32(modifier.total_seconds);
        payload.WriteBool(modifier.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.ice_walls.size(), 65535)));
    for (size_t i = 0; i < message.ice_walls.size() && i < 65535; ++i) {
        const auto& wall = message.ice_walls[i];
        payload.WriteI32(wall.id);
        payload.WriteI32(wall.owner_player_id);
        payload.WriteI32(wall.owner_team);
        payload.WriteI32(wall.cell_x);
        payload.WriteI32(wall.cell_y);
        payload.WriteI32(wall.state);
        payload.WriteF32(wall.state_time);
        payload.WriteF32(wall.hp);
        payload.WriteBool(wall.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.map_objects.size(), 65535)));
    for (size_t i = 0; i < message.map_objects.size() && i < 65535; ++i) {
        const auto& object = message.map_objects[i];
        payload.WriteI32(object.id);
        payload.WriteI32(object.owner_player_id);
        payload.WriteI32(object.owner_team);
        payload.WriteString(object.prototype_id);
        payload.WriteI32(object.cell_x);
        payload.WriteI32(object.cell_y);
        payload.WriteI32(object.object_type);
        payload.WriteI32(object.hp);
        if (object.object_type == static_cast<int>(ObjectType::Unit)) payload.WriteF32(object.stunned_until);
        payload.WriteI32(object.state);
        payload.WriteF32(object.state_time);
        payload.WriteF32(object.death_duration);
        payload.WriteBool(object.collision_enabled);
        payload.WriteBool(object.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.castles.size(), 65535)));
    for (size_t i = 0; i < message.castles.size() && i < 65535; ++i) {
        const auto& castle = message.castles[i];
        payload.WriteI32(castle.id);
        payload.WriteI32(castle.team);
        payload.WriteI32(castle.cell_x);
        payload.WriteI32(castle.cell_y);
        payload.WriteI32(castle.map_object_id);
        payload.WriteI32(castle.level);
        payload.WriteF32(castle.total_energy);
        payload.WriteF32(castle.energy_into_current_level);
        payload.WriteF32(castle.energy_needed_for_next_level);
        payload.WriteI32(castle.charge_port_offset_x);
        payload.WriteI32(castle.charge_port_offset_y);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.fire_storm_dummies.size(), 65535)));
    for (size_t i = 0; i < message.fire_storm_dummies.size() && i < 65535; ++i) {
        const auto& dummy = message.fire_storm_dummies[i];
        payload.WriteI32(dummy.id);
        payload.WriteI32(dummy.owner_player_id);
        payload.WriteI32(dummy.owner_team);
        payload.WriteI32(dummy.cell_x);
        payload.WriteI32(dummy.cell_y);
        payload.WriteI32(dummy.state);
        payload.WriteF32(dummy.state_time);
        payload.WriteF32(dummy.state_duration);
        payload.WriteF32(dummy.idle_lifetime_remaining_seconds);
        payload.WriteBool(dummy.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.fire_storm_casts.size(), 65535)));
    for (size_t i = 0; i < message.fire_storm_casts.size() && i < 65535; ++i) {
        const auto& cast = message.fire_storm_casts[i];
        payload.WriteI32(cast.id);
        payload.WriteI32(cast.owner_player_id);
        payload.WriteI32(cast.owner_team);
        payload.WriteI32(cast.center_cell_x);
        payload.WriteI32(cast.center_cell_y);
        const uint16_t source_count = static_cast<uint16_t>(std::min<size_t>(cast.source_cell_x.size(), 65535));
        payload.WriteU16(source_count);
        for (uint16_t j = 0; j < source_count; ++j) {
            payload.WriteI32(cast.source_cell_x[j]);
            payload.WriteI32(cast.source_cell_y[j]);
        }
        const uint16_t target_count = static_cast<uint16_t>(std::min<size_t>(cast.target_cell_x.size(), 65535));
        payload.WriteU16(target_count);
        for (uint16_t j = 0; j < target_count; ++j) {
            payload.WriteI32(cast.target_cell_x[j]);
            payload.WriteI32(cast.target_cell_y[j]);
        }
        payload.WriteF32(cast.elapsed_seconds);
        payload.WriteF32(cast.duration_seconds);
        payload.WriteBool(cast.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.earth_roots_groups.size(), 65535)));
    for (size_t i = 0; i < message.earth_roots_groups.size() && i < 65535; ++i) {
        const auto& group = message.earth_roots_groups[i];
        payload.WriteI32(group.id);
        payload.WriteI32(group.owner_player_id);
        payload.WriteI32(group.owner_team);
        payload.WriteI32(group.center_cell_x);
        payload.WriteI32(group.center_cell_y);
        payload.WriteI32(group.state);
        payload.WriteF32(group.state_time);
        payload.WriteF32(group.state_duration);
        payload.WriteF32(group.idle_lifetime_remaining_seconds);
        payload.WriteBool(group.active_for_gameplay);
        payload.WriteBool(group.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.grappling_hooks.size(), 65535)));
    for (size_t i = 0; i < message.grappling_hooks.size() && i < 65535; ++i) {
        const auto& hook = message.grappling_hooks[i];
        payload.WriteI32(hook.id);
        payload.WriteI32(hook.owner_player_id);
        payload.WriteI32(hook.owner_team);
        payload.WriteF32(hook.head_pos_x);
        payload.WriteF32(hook.head_pos_y);
        payload.WriteF32(hook.target_pos_x);
        payload.WriteF32(hook.target_pos_y);
        payload.WriteF32(hook.latch_point_x);
        payload.WriteF32(hook.latch_point_y);
        payload.WriteF32(hook.pull_destination_x);
        payload.WriteF32(hook.pull_destination_y);
        payload.WriteI32(hook.phase);
        payload.WriteI32(hook.latch_target_type);
        payload.WriteI32(hook.mode);
        payload.WriteF32(hook.pull_distance_remaining);
        payload.WriteI32(hook.latch_target_id);
        payload.WriteI32(hook.latch_cell_x);
        payload.WriteI32(hook.latch_cell_y);
        payload.WriteBool(hook.latched);
        payload.WriteF32(hook.animation_time);
        payload.WriteF32(hook.pull_elapsed_seconds);
        payload.WriteF32(hook.max_pull_duration_seconds);
        payload.WriteBool(hook.alive);
    }

    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_player_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_player_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_player_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_rune_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_rune_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_rune_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_projectile_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_projectile_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_projectile_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_fire_spirit_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_fire_spirit_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_fire_spirit_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_ice_wall_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_ice_wall_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_ice_wall_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_map_object_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_map_object_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_map_object_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_castle_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_castle_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_castle_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_fire_storm_dummy_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_fire_storm_dummy_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_fire_storm_dummy_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_fire_storm_cast_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_fire_storm_cast_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_fire_storm_cast_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_earth_roots_group_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_earth_roots_group_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_earth_roots_group_ids[i]);
    }
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.removed_grappling_hook_ids.size(), 65535)));
    for (size_t i = 0; i < message.removed_grappling_hook_ids.size() && i < 65535; ++i) {
        payload.WriteI32(message.removed_grappling_hook_ids[i]);
    }
    const auto removed_bands = static_cast<uint16_t>(std::min<size_t>(message.removed_rolling_band_ids.size(), 65535));
    payload.WriteU16(removed_bands);
    for (size_t i = 0; i < removed_bands; ++i) payload.WriteI32(message.removed_rolling_band_ids[i]);
    const auto removed_orbs = static_cast<uint16_t>(std::min<size_t>(message.removed_staff_orb_ids.size(), 65535));
    payload.WriteU16(removed_orbs);
    for (size_t i = 0; i < removed_orbs; ++i) payload.WriteI32(message.removed_staff_orb_ids[i]);

    const auto& raw = payload.Bytes();
    if (raw.size() > snapshot_codec::kMaxBytes) return {};
    const auto compressed = snapshot_codec::Compress(raw);
    BufferWriter envelope;
    envelope.WriteU32(static_cast<uint32_t>(raw.size()));
    const auto& bytes = compressed.empty() ? raw : compressed;
    std::vector<uint8_t> body = envelope.Bytes();
    body.insert(body.end(), bytes.begin(), bytes.end());
    return MakePacket(PacketType::Snapshot, body);
}

std::optional<ServerSnapshotMessage> DecodeSnapshotPayload(const uint8_t* payload_data, size_t payload_size) {
    BufferReader envelope(payload_data, payload_size);
    uint32_t size;
    if (!envelope.ReadU32(size) || size == 0 || size > snapshot_codec::kMaxBytes) return std::nullopt;
    payload_data += sizeof(uint32_t);
    payload_size -= sizeof(uint32_t);
    if (payload_size > size) return std::nullopt;
    std::vector<uint8_t> expanded;
    if (payload_size < size) {
        expanded.resize(size);
        if (!snapshot_codec::Expand(payload_data, payload_size, expanded)) return std::nullopt;
        payload_data = expanded.data();
    }
    BufferReader reader(payload_data, size);
    ServerSnapshotMessage out;
    if (!reader.ReadI32(out.match_id) || !reader.ReadI32(out.server_tick) || !reader.ReadI32(out.snapshot_id) ||
        !reader.ReadI32(out.base_snapshot_id) || !reader.ReadBool(out.is_delta) ||
        !reader.ReadF32(out.simulation_time_seconds) ||
        !reader.ReadF32(out.time_remaining) || !reader.ReadBool(out.zone_enabled) ||
        !reader.ReadF32(out.shrink_tiles_per_second) ||
        !reader.ReadF32(out.min_arena_radius_tiles) || !reader.ReadF32(out.arena_radius_tiles) ||
        !reader.ReadF32(out.arena_radius_world) || !reader.ReadF32(out.arena_center_world_x) ||
        !reader.ReadF32(out.arena_center_world_y) || !reader.ReadU16(out.start_countdown_ticks) ||
        !reader.ReadBool(out.match_running) || !reader.ReadBool(out.match_finished) || !reader.ReadI32(out.red_team_kills) ||
        !reader.ReadI32(out.blue_team_kills)) {
        return std::nullopt;
    }

    uint16_t field_count = 0;
    if (!reader.ReadU16(field_count)) return std::nullopt;
    for (uint16_t i = 0; i < field_count; ++i) {
        HealingFieldCast cast;
        if (!reader.ReadI32(cast.id) || !reader.ReadI32(cast.team) || !reader.ReadF32(cast.center.x) ||
            !reader.ReadF32(cast.center.y) || !reader.ReadBool(cast.descending) ||
            !reader.ReadF32(cast.start_seconds)) return std::nullopt;
        out.healing_fields.push_back(cast);
    }
    uint16_t breach_count = 0;
    if (!reader.ReadU16(breach_count)) return std::nullopt;
    for (uint16_t i = 0; i < breach_count; ++i) {
        BreachCast cast;
        uint8_t direction = 0;
        if (!reader.ReadI32(cast.id) || !reader.ReadI32(cast.earth.x) || !reader.ReadI32(cast.earth.y) ||
            !reader.ReadU8(direction) || !reader.ReadF32(cast.age) || !reader.ReadF32(cast.contact_age) ||
            !reader.ReadF32(cast.end_age) || !reader.ReadF32(cast.stop_distance)) return std::nullopt;
        cast.direction = static_cast<SpellDirection>(direction);
        if (cast.contact_age >= 0) {
            uint8_t target = 0, damage = 0;
            if (!reader.ReadU8(target) || !reader.ReadI32(cast.target_id) || !reader.ReadU8(damage)) return std::nullopt;
            cast.target = static_cast<BreachCast::Target>(target);
            cast.damage = damage;
        }
        if (!cast.Valid()) return std::nullopt;
        out.breaches.push_back(cast);
    }
    uint16_t orb_count = 0;
    if (!reader.ReadU16(orb_count)) return std::nullopt;
    for (uint16_t i = 0; i < orb_count; ++i) {
        StaffOrb orb;
        uint8_t team, element, impact;
        if (!reader.ReadI32(orb.id) || !reader.ReadI32(orb.owner_player_id) ||
            !reader.ReadU8(team) || !reader.ReadU8(element) ||
            !reader.ReadF32(orb.origin.x) || !reader.ReadF32(orb.origin.y) ||
            !reader.ReadF32(orb.direction.x) || !reader.ReadF32(orb.direction.y) ||
            !reader.ReadF32(orb.age) || !reader.ReadU8(impact)) return std::nullopt;
        orb.team = team;
        orb.element = static_cast<RuneType>(element);
        orb.impact = static_cast<StaffOrb::Impact>(impact);
        if (orb.impact != StaffOrb::Impact::Flying &&
            (!reader.ReadF32(orb.impact_age) || !reader.ReadI32(orb.target_id))) return std::nullopt;
        if (orb.impact == StaffOrb::Impact::Blink &&
            (!reader.ReadF32(orb.departure.x) || !reader.ReadF32(orb.departure.y) ||
             !reader.ReadF32(orb.landing.x) || !reader.ReadF32(orb.landing.y))) return std::nullopt;
        if (!orb.Valid()) return std::nullopt;
        out.staff_orbs.push_back(orb);
    }
    uint16_t band_count = 0;
    if (!reader.ReadU16(band_count)) return std::nullopt;
    for (uint16_t i = 0; i < band_count; ++i) {
        RollingBand band;
        uint8_t team, direction, tiles;
        if (!reader.ReadI32(band.id) || !reader.ReadI32(band.start.x) || !reader.ReadI32(band.start.y) ||
            !reader.ReadU8(team) || !reader.ReadU8(direction) || !reader.ReadU8(tiles) ||
            !reader.ReadF32(band.start_seconds)) return std::nullopt;
        band.team = team;
        band.direction = static_cast<SpellDirection>(direction);
        band.tiles = tiles;
        if (!band.Valid()) return std::nullopt;
        out.rolling_bands.push_back(band);
    }
    uint16_t kill_timeline_count = 0;
    if (!reader.ReadU16(kill_timeline_count)) return std::nullopt;
    out.kill_timeline.reserve(kill_timeline_count);
    for (uint16_t i = 0; i < kill_timeline_count; ++i) {
        KillTimelinePoint point;
        if (!reader.ReadF32(point.elapsed_seconds) || !reader.ReadI32(point.red_team_kills) ||
            !reader.ReadI32(point.blue_team_kills)) {
            return std::nullopt;
        }
        out.kill_timeline.push_back(point);
    }

    uint16_t player_count = 0;
    if (!reader.ReadU16(player_count) || player_count > 32) return std::nullopt;
    out.players.reserve(player_count);
    for (uint16_t i = 0; i < player_count; ++i) {
        PlayerSnapshot player;
        if (!reader.ReadI32(player.id) || !reader.ReadI32(player.team) || !reader.ReadF32(player.pos_x) ||
            !reader.ReadF32(player.pos_y) || !reader.ReadF32(player.vel_x) || !reader.ReadF32(player.vel_y) ||
            !reader.ReadU8(player.knockback_ticks) ||
            (player.knockback_ticks && (!reader.ReadF32(player.knockback_x) || !reader.ReadF32(player.knockback_y))) ||
            !reader.ReadF32(player.aim_dir_x) || !reader.ReadF32(player.aim_dir_y) ||
            (out.is_delta && !reader.ReadBool(player.frame_only))) return std::nullopt;
        if (player.frame_only) {
            if (!reader.ReadI32(player.facing) || !reader.ReadI32(player.action_state) ||
                !reader.ReadF32(player.mana) || !reader.ReadF32(player.melee_active_remaining) ||
                !reader.ReadF32(player.melee_cooldown_remaining) || !reader.ReadF32(player.mastery_charge_seconds) ||
                !reader.ReadF32(player.mastery_cooldown_remaining) || !reader.ReadF32(player.grappling_cooldown_remaining) ||
                !reader.ReadI32(player.last_processed_move_seq)) return std::nullopt;
            out.players.push_back(std::move(player));
            continue;
        }
        if (!reader.ReadI32(player.hp) ||
            !reader.ReadI32(player.kills) || !reader.ReadI32(player.deaths) ||
            !reader.ReadI32(player.assists) || !reader.ReadF32(player.castle_energy) ||
            !reader.ReadBool(player.alive) || !reader.ReadBool(player.riding_band) ||
            !reader.ReadU8(player.opponent_opacity) || !reader.ReadI32(player.facing) ||
            !reader.ReadI32(player.action_state)) return std::nullopt;
        bool recent;
        if (!reader.ReadBool(recent)) return std::nullopt;
        if (recent) {
            auto& swing = player.last_swing;
            uint8_t mastery;
            if (!reader.ReadF32(swing.start_seconds) || !reader.ReadF32(swing.aim_x) ||
                !reader.ReadF32(swing.aim_y) || !reader.ReadU8(mastery) ||
                mastery > static_cast<uint8_t>(MasteryAction::WideSwing) || !reader.ReadString(swing.weapon))
                return std::nullopt;
            swing.mastery = static_cast<MasteryAction>(mastery);
        }
        if (!reader.ReadF32(player.melee_active_remaining) ||
            !reader.ReadF32(player.melee_cooldown_remaining) ||
            !reader.ReadCastleSkills(player.weapon_mastery, player.stat_upgrades) ||
            !reader.ReadF32(player.mastery_charge_seconds) ||
            !reader.ReadF32(player.mastery_cooldown_remaining) ||
            !reader.ReadF32(player.mastery_cooldown_total)) return std::nullopt;
        uint8_t strike = 0;
        if (!reader.ReadU8(strike) || strike > static_cast<uint8_t>(MasteryAction::WideSwing)) return std::nullopt;
        player.mastery_strike = static_cast<MasteryAction>(strike);
        if (player.mastery_strike == MasteryAction::SwordDash &&
            (!reader.ReadF32(player.dash_start_x) || !reader.ReadF32(player.dash_start_y) ||
             !reader.ReadF32(player.dash_end_x) || !reader.ReadF32(player.dash_end_y))) return std::nullopt;
        if (!reader.ReadI32(player.last_inventory_sync_seq) || !reader.ReadBool(player.rune_placing_mode) ||
            !reader.ReadI32(player.selected_rune_slot) || !reader.ReadI32(player.selected_rune_type)) {
            return std::nullopt;
        }

        uint16_t count = 0;
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.rune_slots.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            int32_t value = 0;
            if (!reader.ReadI32(value)) return std::nullopt;
            player.rune_slots.push_back(value);
        }

        if (!reader.ReadF32(player.mana) || !reader.ReadF32(player.max_mana) ||
            !reader.ReadF32(player.grappling_cooldown_remaining) || !reader.ReadF32(player.grappling_cooldown_total)) {
            return std::nullopt;
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.rune_cooldown_remaining.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            float value = 0.0f;
            if (!reader.ReadF32(value)) return std::nullopt;
            player.rune_cooldown_remaining.push_back(value);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.rune_cooldown_total.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            float value = 0.0f;
            if (!reader.ReadF32(value)) return std::nullopt;
            player.rune_cooldown_total.push_back(value);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.rune_charge_counts.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            int32_t value = 0;
            if (!reader.ReadI32(value)) return std::nullopt;
            player.rune_charge_counts.push_back(value);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.status_effects.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            PlayerSnapshot::StatusEffectSnapshot status;
            if (!reader.ReadI32(status.type) || !reader.ReadF32(status.remaining_seconds) ||
                !reader.ReadF32(status.total_seconds) || !reader.ReadF32(status.magnitude_per_second) ||
                !reader.ReadBool(status.visible) || !reader.ReadBool(status.is_buff) ||
                !reader.ReadI32(status.source_id) || !reader.ReadF32(status.progress) ||
                !reader.ReadF32(status.source_elapsed_seconds) || !reader.ReadF32(status.burn_duration_seconds) ||
                !reader.ReadF32(status.movement_speed_multiplier) || !reader.ReadBool(status.source_active) ||
                !reader.ReadI32(status.origin_source_id) || !reader.ReadI32(status.source_owner_player_id) ||
                !reader.ReadString(status.composite_effect_id)) {
                return std::nullopt;
            }
            player.status_effects.push_back(status);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.item_slots.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            std::string value;
            if (!reader.ReadString(value)) return std::nullopt;
            player.item_slots.push_back(value);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.item_slot_counts.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            int32_t value = 0;
            if (!reader.ReadI32(value)) return std::nullopt;
            player.item_slot_counts.push_back(value);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.item_slot_cooldown_remaining.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            float value = 0.0f;
            if (!reader.ReadF32(value)) return std::nullopt;
            player.item_slot_cooldown_remaining.push_back(value);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.item_slot_cooldown_total.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            float value = 0.0f;
            if (!reader.ReadF32(value)) return std::nullopt;
            player.item_slot_cooldown_total.push_back(value);
        }
        if (!reader.ReadU16(count) || count > 256) return std::nullopt;
        player.weapon_slots.reserve(count);
        for (uint16_t j = 0; j < count; ++j) {
            std::string value;
            if (!reader.ReadString(value)) return std::nullopt;
            player.weapon_slots.push_back(value);
        }
        if (!reader.ReadBool(player.awaiting_respawn) || !reader.ReadF32(player.respawn_remaining) ||
            !reader.ReadI32(player.last_processed_move_seq)) {
            return std::nullopt;
        }
        out.players.push_back(player);
    }

    uint16_t rune_count = 0;
    if (!reader.ReadU16(rune_count)) return std::nullopt;
    out.runes.reserve(rune_count);
    for (uint16_t i = 0; i < rune_count; ++i) {
        RuneSnapshot rune;
        if (!reader.ReadI32(rune.id) || !reader.ReadI32(rune.owner_player_id) || !reader.ReadI32(rune.owner_team) ||
            !reader.ReadI32(rune.x) || !reader.ReadI32(rune.y) || !reader.ReadI32(rune.rune_type) ||
            !reader.ReadI32(rune.placement_order) || !reader.ReadBool(rune.active) ||
            !reader.ReadBool(rune.volatile_cast) || !reader.ReadF32(rune.activation_total_seconds) ||
            !reader.ReadF32(rune.activation_remaining_seconds) || !reader.ReadBool(rune.creates_influence_zone) ||
            !reader.ReadI32(rune.earth_trap_state) || !reader.ReadF32(rune.earth_state_time) ||
            !reader.ReadF32(rune.earth_state_duration) || !reader.ReadBool(rune.earth_roots_spawned) ||
            !reader.ReadI32(rune.earth_roots_group_id) ||
            !reader.ReadI32(rune.fire_storm_original_owner_player_id) ||
            !reader.ReadI32(rune.fire_storm_original_owner_team) ||
            !reader.ReadI32(rune.fire_storm_original_rune_type) ||
            !reader.ReadBool(rune.fire_storm_temporary) ||
            !reader.ReadBool(rune.fire_storm_source_rune) ||
            !reader.ReadF32(rune.fire_storm_remaining_seconds) ||
            !reader.ReadI32(rune.fire_storm_visual_state) ||
            !reader.ReadF32(rune.fire_storm_visual_state_time) ||
            !reader.ReadF32(rune.fire_storm_visual_state_duration) ||
            !reader.ReadBool(rune.fire_storm_revert_after_death) ||
            !reader.ReadBool(rune.fire_storm_pending_removal) ||
            !reader.ReadBool(rune.castle_charging) ||
            !reader.ReadI32(rune.castle_id) ||
            !reader.ReadF32(rune.castle_charge_elapsed_seconds)) {
            return std::nullopt;
        }
        out.runes.push_back(rune);
    }

    uint16_t projectile_count = 0;
    if (!reader.ReadU16(projectile_count)) return std::nullopt;
    out.projectiles.reserve(projectile_count);
    for (uint16_t i = 0; i < projectile_count; ++i) {
        ProjectileSnapshot projectile;
        if (!reader.ReadI32(projectile.id) || !reader.ReadI32(projectile.owner_player_id) ||
            !reader.ReadI32(projectile.owner_team) || !reader.ReadF32(projectile.pos_x) ||
            !reader.ReadF32(projectile.pos_y) || !reader.ReadF32(projectile.vel_x) ||
            !reader.ReadF32(projectile.vel_y) || !reader.ReadF32(projectile.radius) ||
            !reader.ReadI32(projectile.damage) || !reader.ReadString(projectile.animation_key) ||
            !reader.ReadBool(projectile.emitter_enabled) || !reader.ReadI32(projectile.emitter_emit_every_frames) ||
            !reader.ReadI32(projectile.emitter_frame_counter) || !reader.ReadBool(projectile.alive)) {
            return std::nullopt;
        }
        out.projectiles.push_back(projectile);
    }

    uint16_t fire_spirit_count = 0;
    if (!reader.ReadU16(fire_spirit_count)) return std::nullopt;
    out.fire_spirits.reserve(fire_spirit_count);
    for (uint16_t i = 0; i < fire_spirit_count; ++i) {
        FireSpiritSnapshot spirit;
        if (!reader.ReadI32(spirit.id) || !reader.ReadI32(spirit.flower_object_id) ||
            !reader.ReadI32(spirit.owner_player_id) || !reader.ReadI32(spirit.owner_team) ||
            !reader.ReadI32(spirit.state) || !reader.ReadF32(spirit.pos_x) || !reader.ReadF32(spirit.pos_y) ||
            !reader.ReadF32(spirit.vel_x) || !reader.ReadF32(spirit.vel_y) ||
            !reader.ReadF32(spirit.target_world_x) || !reader.ReadF32(spirit.target_world_y) ||
            !reader.ReadI32(spirit.spawn_order) || !reader.ReadF32(spirit.age_seconds) ||
            !reader.ReadF32(spirit.launch_world_x) || !reader.ReadF32(spirit.launch_world_y) ||
            !reader.ReadF32(spirit.impact_world_x) || !reader.ReadF32(spirit.impact_world_y) ||
            !reader.ReadF32(spirit.launch_time_seconds) || !reader.ReadF32(spirit.impact_time_seconds) ||
            !reader.ReadF32(spirit.travel_duration_seconds) || !reader.ReadF32(spirit.peak_height) ||
            !reader.ReadF32(spirit.projectile_animation_time) || !reader.ReadBool(spirit.alive)) {
            return std::nullopt;
        }
        out.fire_spirits.push_back(spirit);
    }

    uint16_t fire_wave_segment_count = 0;
    if (!reader.ReadU16(fire_wave_segment_count)) return std::nullopt;
    out.fire_wave_segments.reserve(fire_wave_segment_count);
    for (uint16_t i = 0; i < fire_wave_segment_count; ++i) {
        FireWaveSegmentSnapshot segment;
        if (!reader.ReadI32(segment.id) || !reader.ReadI32(segment.source_spirit_id) ||
            !reader.ReadI32(segment.owner_player_id) || !reader.ReadI32(segment.owner_team) ||
            !reader.ReadI32(segment.segment_index) || !reader.ReadF32(segment.origin_world_x) ||
            !reader.ReadF32(segment.origin_world_y) || !reader.ReadF32(segment.direction_radians) ||
            !reader.ReadF32(segment.start_time_seconds) || !reader.ReadF32(segment.duration_seconds) ||
            !reader.ReadF32(segment.range_world) || !reader.ReadBool(segment.alive)) {
            return std::nullopt;
        }
        out.fire_wave_segments.push_back(segment);
    }

    uint16_t embers_modifier_count = 0;
    if (!reader.ReadU16(embers_modifier_count)) return std::nullopt;
    out.embers_tile_modifiers.reserve(embers_modifier_count);
    for (uint16_t i = 0; i < embers_modifier_count; ++i) {
        EmbersTileModifierSnapshot modifier;
        if (!reader.ReadI32(modifier.id) || !reader.ReadI32(modifier.source_spirit_id) ||
            !reader.ReadI32(modifier.owner_player_id) || !reader.ReadI32(modifier.owner_team) ||
            !reader.ReadI32(modifier.cell_x) || !reader.ReadI32(modifier.cell_y) ||
            !reader.ReadF32(modifier.remaining_seconds) || !reader.ReadF32(modifier.total_seconds) ||
            !reader.ReadBool(modifier.alive)) {
            return std::nullopt;
        }
        out.embers_tile_modifiers.push_back(modifier);
    }

    uint16_t wall_count = 0;
    if (!reader.ReadU16(wall_count)) return std::nullopt;
    out.ice_walls.reserve(wall_count);
    for (uint16_t i = 0; i < wall_count; ++i) {
        IceWallSnapshot wall;
        if (!reader.ReadI32(wall.id) || !reader.ReadI32(wall.owner_player_id) || !reader.ReadI32(wall.owner_team) ||
            !reader.ReadI32(wall.cell_x) || !reader.ReadI32(wall.cell_y) || !reader.ReadI32(wall.state) ||
            !reader.ReadF32(wall.state_time) || !reader.ReadF32(wall.hp) || !reader.ReadBool(wall.alive)) {
            return std::nullopt;
        }
        out.ice_walls.push_back(wall);
    }

    uint16_t object_count = 0;
    if (!reader.ReadU16(object_count)) return std::nullopt;
    out.map_objects.reserve(object_count);
    for (uint16_t i = 0; i < object_count; ++i) {
        MapObjectSnapshot object;
        if (!reader.ReadI32(object.id) || !reader.ReadI32(object.owner_player_id) ||
            !reader.ReadI32(object.owner_team) || !reader.ReadString(object.prototype_id) || !reader.ReadI32(object.cell_x) ||
            !reader.ReadI32(object.cell_y) || !reader.ReadI32(object.object_type) || !reader.ReadI32(object.hp) ||
            (object.object_type == static_cast<int>(ObjectType::Unit) && !reader.ReadF32(object.stunned_until)) ||
            !reader.ReadI32(object.state) || !reader.ReadF32(object.state_time) ||
            !reader.ReadF32(object.death_duration) || !reader.ReadBool(object.collision_enabled) ||
            !reader.ReadBool(object.alive)) {
            return std::nullopt;
        }
        out.map_objects.push_back(object);
    }

    uint16_t castle_count = 0;
    if (!reader.ReadU16(castle_count)) return std::nullopt;
    out.castles.reserve(castle_count);
    for (uint16_t i = 0; i < castle_count; ++i) {
        CastleSnapshot castle;
        if (!reader.ReadI32(castle.id) || !reader.ReadI32(castle.team) || !reader.ReadI32(castle.cell_x) ||
            !reader.ReadI32(castle.cell_y) || !reader.ReadI32(castle.map_object_id) ||
            !reader.ReadI32(castle.level) || !reader.ReadF32(castle.total_energy) ||
            !reader.ReadF32(castle.energy_into_current_level) ||
            !reader.ReadF32(castle.energy_needed_for_next_level) ||
            !reader.ReadI32(castle.charge_port_offset_x) ||
            !reader.ReadI32(castle.charge_port_offset_y)) {
            return std::nullopt;
        }
        out.castles.push_back(castle);
    }

    uint16_t dummy_count = 0;
    if (!reader.ReadU16(dummy_count)) return std::nullopt;
    out.fire_storm_dummies.reserve(dummy_count);
    for (uint16_t i = 0; i < dummy_count; ++i) {
        FireStormDummySnapshot dummy;
        if (!reader.ReadI32(dummy.id) || !reader.ReadI32(dummy.owner_player_id) || !reader.ReadI32(dummy.owner_team) ||
            !reader.ReadI32(dummy.cell_x) || !reader.ReadI32(dummy.cell_y) || !reader.ReadI32(dummy.state) ||
            !reader.ReadF32(dummy.state_time) || !reader.ReadF32(dummy.state_duration) ||
            !reader.ReadF32(dummy.idle_lifetime_remaining_seconds) ||
            !reader.ReadBool(dummy.alive)) {
            return std::nullopt;
        }
        out.fire_storm_dummies.push_back(dummy);
    }

    uint16_t cast_count = 0;
    if (!reader.ReadU16(cast_count)) return std::nullopt;
    out.fire_storm_casts.reserve(cast_count);
    for (uint16_t i = 0; i < cast_count; ++i) {
        FireStormCastSnapshot cast;
        if (!reader.ReadI32(cast.id) || !reader.ReadI32(cast.owner_player_id) || !reader.ReadI32(cast.owner_team) ||
            !reader.ReadI32(cast.center_cell_x) || !reader.ReadI32(cast.center_cell_y)) {
            return std::nullopt;
        }
        uint16_t source_count = 0;
        if (!reader.ReadU16(source_count)) {
            return std::nullopt;
        }
        cast.source_cell_x.reserve(source_count);
        cast.source_cell_y.reserve(source_count);
        for (uint16_t j = 0; j < source_count; ++j) {
            int32_t x = 0;
            int32_t y = 0;
            if (!reader.ReadI32(x) || !reader.ReadI32(y)) {
                return std::nullopt;
            }
            cast.source_cell_x.push_back(x);
            cast.source_cell_y.push_back(y);
        }
        uint16_t target_count = 0;
        if (!reader.ReadU16(target_count)) {
            return std::nullopt;
        }
        cast.target_cell_x.reserve(target_count);
        cast.target_cell_y.reserve(target_count);
        for (uint16_t j = 0; j < target_count; ++j) {
            int32_t x = 0;
            int32_t y = 0;
            if (!reader.ReadI32(x) || !reader.ReadI32(y)) {
                return std::nullopt;
            }
            cast.target_cell_x.push_back(x);
            cast.target_cell_y.push_back(y);
        }
        if (
            !reader.ReadF32(cast.elapsed_seconds) || !reader.ReadF32(cast.duration_seconds) ||
            !reader.ReadBool(cast.alive)) {
            return std::nullopt;
        }
        out.fire_storm_casts.push_back(cast);
    }

    uint16_t roots_count = 0;
    if (!reader.ReadU16(roots_count)) return std::nullopt;
    out.earth_roots_groups.reserve(roots_count);
    for (uint16_t i = 0; i < roots_count; ++i) {
        EarthRootsGroupSnapshot group;
        if (!reader.ReadI32(group.id) || !reader.ReadI32(group.owner_player_id) || !reader.ReadI32(group.owner_team) ||
            !reader.ReadI32(group.center_cell_x) || !reader.ReadI32(group.center_cell_y) ||
            !reader.ReadI32(group.state) || !reader.ReadF32(group.state_time) ||
            !reader.ReadF32(group.state_duration) || !reader.ReadF32(group.idle_lifetime_remaining_seconds) ||
            !reader.ReadBool(group.active_for_gameplay) || !reader.ReadBool(group.alive)) {
            return std::nullopt;
        }
        out.earth_roots_groups.push_back(group);
    }

    uint16_t hook_count = 0;
    if (!reader.ReadU16(hook_count)) return std::nullopt;
    out.grappling_hooks.reserve(hook_count);
    for (uint16_t i = 0; i < hook_count; ++i) {
        GrapplingHookSnapshot hook;
        if (!reader.ReadI32(hook.id) || !reader.ReadI32(hook.owner_player_id) || !reader.ReadI32(hook.owner_team) ||
            !reader.ReadF32(hook.head_pos_x) || !reader.ReadF32(hook.head_pos_y) ||
            !reader.ReadF32(hook.target_pos_x) || !reader.ReadF32(hook.target_pos_y) ||
            !reader.ReadF32(hook.latch_point_x) || !reader.ReadF32(hook.latch_point_y) ||
            !reader.ReadF32(hook.pull_destination_x) || !reader.ReadF32(hook.pull_destination_y) ||
            !reader.ReadI32(hook.phase) || !reader.ReadI32(hook.latch_target_type) ||
            !reader.ReadI32(hook.mode) ||
            !reader.ReadF32(hook.pull_distance_remaining) ||
            !reader.ReadI32(hook.latch_target_id) || !reader.ReadI32(hook.latch_cell_x) ||
            !reader.ReadI32(hook.latch_cell_y) || !reader.ReadBool(hook.latched) ||
            !reader.ReadF32(hook.animation_time) || !reader.ReadF32(hook.pull_elapsed_seconds) ||
            !reader.ReadF32(hook.max_pull_duration_seconds) || !reader.ReadBool(hook.alive)) {
            return std::nullopt;
        }
        out.grappling_hooks.push_back(hook);
    }

    uint16_t removed_player_count = 0;
    if (!reader.ReadU16(removed_player_count)) return std::nullopt;
    out.removed_player_ids.reserve(removed_player_count);
    for (uint16_t i = 0; i < removed_player_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_player_ids.push_back(id);
    }

    uint16_t removed_rune_count = 0;
    if (!reader.ReadU16(removed_rune_count)) return std::nullopt;
    out.removed_rune_ids.reserve(removed_rune_count);
    for (uint16_t i = 0; i < removed_rune_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_rune_ids.push_back(id);
    }

    uint16_t removed_projectile_count = 0;
    if (!reader.ReadU16(removed_projectile_count)) return std::nullopt;
    out.removed_projectile_ids.reserve(removed_projectile_count);
    for (uint16_t i = 0; i < removed_projectile_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_projectile_ids.push_back(id);
    }

    uint16_t removed_fire_spirit_count = 0;
    if (!reader.ReadU16(removed_fire_spirit_count)) return std::nullopt;
    out.removed_fire_spirit_ids.reserve(removed_fire_spirit_count);
    for (uint16_t i = 0; i < removed_fire_spirit_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_fire_spirit_ids.push_back(id);
    }

    uint16_t removed_wall_count = 0;
    if (!reader.ReadU16(removed_wall_count)) return std::nullopt;
    out.removed_ice_wall_ids.reserve(removed_wall_count);
    for (uint16_t i = 0; i < removed_wall_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_ice_wall_ids.push_back(id);
    }

    uint16_t removed_object_count = 0;
    if (!reader.ReadU16(removed_object_count)) return std::nullopt;
    out.removed_map_object_ids.reserve(removed_object_count);
    for (uint16_t i = 0; i < removed_object_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_map_object_ids.push_back(id);
    }

    uint16_t removed_castle_count = 0;
    if (!reader.ReadU16(removed_castle_count)) return std::nullopt;
    out.removed_castle_ids.reserve(removed_castle_count);
    for (uint16_t i = 0; i < removed_castle_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_castle_ids.push_back(id);
    }

    uint16_t removed_dummy_count = 0;
    if (!reader.ReadU16(removed_dummy_count)) return std::nullopt;
    out.removed_fire_storm_dummy_ids.reserve(removed_dummy_count);
    for (uint16_t i = 0; i < removed_dummy_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_fire_storm_dummy_ids.push_back(id);
    }

    uint16_t removed_cast_count = 0;
    if (!reader.ReadU16(removed_cast_count)) return std::nullopt;
    out.removed_fire_storm_cast_ids.reserve(removed_cast_count);
    for (uint16_t i = 0; i < removed_cast_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_fire_storm_cast_ids.push_back(id);
    }

    uint16_t removed_roots_count = 0;
    if (!reader.ReadU16(removed_roots_count)) return std::nullopt;
    out.removed_earth_roots_group_ids.reserve(removed_roots_count);
    for (uint16_t i = 0; i < removed_roots_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_earth_roots_group_ids.push_back(id);
    }

    uint16_t removed_hook_count = 0;
    if (!reader.ReadU16(removed_hook_count)) return std::nullopt;
    out.removed_grappling_hook_ids.reserve(removed_hook_count);
    for (uint16_t i = 0; i < removed_hook_count; ++i) {
        int32_t id = 0;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_grappling_hook_ids.push_back(id);
    }
    uint16_t removed_bands = 0;
    if (!reader.ReadU16(removed_bands)) return std::nullopt;
    for (uint16_t i = 0; i < removed_bands; ++i) {
        int32_t id;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_rolling_band_ids.push_back(id);
    }
    uint16_t removed_orbs = 0;
    if (!reader.ReadU16(removed_orbs)) return std::nullopt;
    for (uint16_t i = 0; i < removed_orbs; ++i) {
        int32_t id;
        if (!reader.ReadI32(id)) return std::nullopt;
        out.removed_staff_orb_ids.push_back(id);
    }

    if (!reader.End()) return std::nullopt;
    return out;
}

std::vector<uint8_t> EncodeLobbyStatePacket(const LobbyStateMessage& message) {
    BufferWriter payload;
    payload.WriteBool(message.host_can_start);
    payload.WriteBool(message.auto_fill);
    payload.WriteBool(message.allow_cheats);
    payload.WriteI32(message.mode_type);
    payload.WriteI32(message.round_time_seconds);
    payload.WriteI32(message.best_of_target_kills);
    payload.WriteBool(message.zone_enabled);
    payload.WriteF32(message.shrink_tiles_per_second);
    payload.WriteF32(message.shrink_start_seconds);
    payload.WriteF32(message.min_arena_radius_tiles);
    payload.WriteString(message.selected_map_key);
    payload.WriteString(message.selected_map_label);
    payload.WriteI32(message.preview_generation);
    payload.WriteBytes(message.preview_png_bytes);
    payload.WriteU16(static_cast<uint16_t>(std::min<size_t>(message.players.size(), 65535)));
    for (size_t i = 0; i < message.players.size() && i < 65535; ++i) {
        payload.WriteI32(message.players[i].player_id);
        payload.WriteString(message.players[i].name);
        payload.WriteI32(message.players[i].team);
    }
    return MakePacket(PacketType::LobbyState, payload.Bytes());
}

std::optional<LobbyStateMessage> DecodeLobbyStatePayload(const uint8_t* payload_data, size_t payload_size) {
    BufferReader reader(payload_data, payload_size);
    LobbyStateMessage out;
    if (!reader.ReadBool(out.host_can_start) || !reader.ReadBool(out.auto_fill) ||
        !reader.ReadBool(out.allow_cheats) || !reader.ReadI32(out.mode_type) ||
        !reader.ReadI32(out.round_time_seconds) || !reader.ReadI32(out.best_of_target_kills) ||
        !reader.ReadBool(out.zone_enabled) || !reader.ReadF32(out.shrink_tiles_per_second) ||
        !reader.ReadF32(out.shrink_start_seconds) ||
        !reader.ReadF32(out.min_arena_radius_tiles) || !reader.ReadString(out.selected_map_key) ||
        !reader.ReadString(out.selected_map_label) || !reader.ReadI32(out.preview_generation) ||
        !reader.ReadBytes(out.preview_png_bytes)) {
        return std::nullopt;
    }
    uint16_t player_count = 0;
    if (!reader.ReadU16(player_count) || player_count > 32) return std::nullopt;
    out.players.reserve(player_count);
    for (uint16_t i = 0; i < player_count; ++i) {
        LobbyPlayerInfo info;
        if (!reader.ReadI32(info.player_id) || !reader.ReadString(info.name) || !reader.ReadI32(info.team)) {
            return std::nullopt;
        }
        out.players.push_back(info);
    }
    if (!reader.End()) return std::nullopt;
    return out;
}

std::vector<uint8_t> EncodeMatchStartPacket(const MatchStartMessage& message) {
    BufferWriter payload;
    payload.WriteBool(message.start);
    payload.WriteI32(message.transfer_id);
    payload.WriteString(message.map_key);
    return MakePacket(PacketType::MatchStart, payload.Bytes());
}

std::optional<MatchStartMessage> DecodeMatchStartPayload(const uint8_t* payload_data, size_t payload_size) {
    BufferReader reader(payload_data, payload_size);
    MatchStartMessage out;
    if (!reader.ReadBool(out.start) || !reader.ReadI32(out.transfer_id) || !reader.ReadString(out.map_key) ||
        !reader.End()) {
        return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeMapTransferBeginPacket(const MapTransferBeginMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.transfer_id);
    payload.WriteString(message.map_key);
    payload.WriteString(message.map_filename);
    payload.WriteU32(message.total_bytes);
    payload.WriteU32(message.chunk_count);
    payload.WriteU32(message.checksum);
    return MakePacket(PacketType::MapTransferBegin, payload.Bytes());
}

std::optional<MapTransferBeginMessage> DecodeMapTransferBeginPayload(const uint8_t* payload_data, size_t payload_size) {
    BufferReader reader(payload_data, payload_size);
    MapTransferBeginMessage out;
    if (!reader.ReadI32(out.transfer_id) || !reader.ReadString(out.map_key) || !reader.ReadString(out.map_filename) ||
        !reader.ReadU32(out.total_bytes) || !reader.ReadU32(out.chunk_count) || !reader.ReadU32(out.checksum) ||
        !reader.End() || out.transfer_id <= 0 || out.total_bytes == 0 || out.total_bytes > Constants::kMaxMapTransferBytes ||
        out.map_filename.size() > 256 || out.map_key.size() > 256 ||
        out.chunk_count != 1 + (out.total_bytes - 1) / Constants::kMapTransferChunkBytes) {
        return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeMapTransferChunkPacket(const MapTransferChunkMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.transfer_id);
    payload.WriteU32(message.chunk_index);
    payload.WriteBytes(message.bytes);
    return MakePacket(PacketType::MapTransferChunk, payload.Bytes());
}

std::optional<MapTransferChunkMessage> DecodeMapTransferChunkPayload(const uint8_t* payload_data, size_t payload_size) {
    BufferReader reader(payload_data, payload_size);
    MapTransferChunkMessage out;
    if (!reader.ReadI32(out.transfer_id) || !reader.ReadU32(out.chunk_index) ||
        payload_size > Constants::kMapTransferChunkBytes + 12 || !reader.ReadBytes(out.bytes) || out.bytes.empty() ||
        out.bytes.size() > Constants::kMapTransferChunkBytes || !reader.End()) {
        return std::nullopt;
    }
    return out;
}

std::vector<uint8_t> EncodeMapTransferCompletePacket(const MapTransferCompleteMessage& message) {
    BufferWriter payload;
    payload.WriteI32(message.transfer_id);
    payload.WriteU32(message.checksum);
    return MakePacket(PacketType::MapTransferComplete, payload.Bytes());
}

std::optional<MapTransferCompleteMessage> DecodeMapTransferCompletePayload(const uint8_t* payload_data,
                                                                           size_t payload_size) {
    BufferReader reader(payload_data, payload_size);
    MapTransferCompleteMessage out;
    if (!reader.ReadI32(out.transfer_id) || !reader.ReadU32(out.checksum) || !reader.End()) {
        return std::nullopt;
    }
    return out;
}

bool DecodePacketHeader(const uint8_t* data, size_t data_size, DecodedPacketHeader& out_header) {
    if (data == nullptr || data_size < kHeaderSize) {
        return false;
    }

    BufferReader reader(data, data_size);
    uint32_t magic = 0;
    uint16_t version = 0;
    uint8_t type = 0;
    uint8_t flags = 0;
    uint32_t payload_size = 0;
    if (!reader.ReadU32(magic) || !reader.ReadU16(version) || !reader.ReadU8(type) || !reader.ReadU8(flags) ||
        !reader.ReadU32(payload_size)) {
        return false;
    }
    (void)flags;

    if (magic != kMagic) {
        return false;
    }
    if (kHeaderSize + payload_size != data_size) {
        return false;
    }

    out_header.type = static_cast<PacketType>(type);
    out_header.payload = data + kHeaderSize;
    out_header.payload_size = payload_size;
    out_header.version_ok = (version == kProtocolVersion);
    return true;
}

}  // namespace binary
