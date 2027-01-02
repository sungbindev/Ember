/*
 * ------------------------------------------------------------------------
 * 名称：json-movie-codec.cpp
 * 说明：录像文件编码与解码的 JSON 实现。
 * 作者：sungbin
 * 邮箱：sungbin@3578.cn
 * 日期：2026-12-23
 * 备注：初始状态的主机字节块用 Base64 放在 state.machine，帧号与制式同在 state 里。
 * ------------------------------------------------------------------------
 */

#include "infra/movie/json-movie-codec.hpp"

#include <algorithm>
#include <array>
#include <nlohmann/json.hpp>
#include <variant>

#include "contracts/movie/movie-error.hpp"
#include "shared/errors/core-error.hpp"
#include "shared/i18n/i18n.hpp"

namespace ember::infra::movie {

using ::ember::i18n::tr;

namespace rt = contracts::runtime;
namespace hw = contracts::hardware;
using nlohmann::json;

namespace {

constexpr const char* FORMAT_NAME = "ember-movie";
constexpr int FORMAT_VERSION = 2;
/** 初始状态的最大字节数，与整个录像文件的上限一致。 */
constexpr std::size_t MAX_STATE_BYTES = 256U * 1024U * 1024U;
constexpr char BASE64_ALPHABET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

[[noreturn]] void invalid(const std::string& reason) { throw shared::CoreError(contracts::movie::ERROR_INVALID_MOVIE, tr("录像文件不合格：") + reason); }

const char* mouseKindName(hw::MouseKind kind) {
  switch (kind) {
    case hw::MouseKind::Move: return "move";
    case hw::MouseKind::Down: return "down";
    case hw::MouseKind::Up: return "up";
    case hw::MouseKind::Wheel: return "wheel";
    case hw::MouseKind::Leave: return "leave";
  }
  return "move";
}

hw::MouseKind mouseKindOf(const std::string& name) {
  if (name == "move") return hw::MouseKind::Move;
  if (name == "down") return hw::MouseKind::Down;
  if (name == "up") return hw::MouseKind::Up;
  if (name == "wheel") return hw::MouseKind::Wheel;
  if (name == "leave") return hw::MouseKind::Leave;
  invalid(tr("鼠标事件的 action 不认识：") + name);
}

/** 字节块编码成 Base64。 */
std::string encodeBase64(std::span<const std::uint8_t> bytes) {
  std::string text;
  text.reserve((bytes.size() + 2) / 3 * 4);
  for (std::size_t at = 0; at < bytes.size(); at += 3) {
    const std::uint32_t a = bytes[at];
    const std::uint32_t b = at + 1 < bytes.size() ? bytes[at + 1] : 0;
    const std::uint32_t c = at + 2 < bytes.size() ? bytes[at + 2] : 0;
    const std::uint32_t value = (a << 16) | (b << 8) | c;
    text.push_back(BASE64_ALPHABET[(value >> 18) & 63]);
    text.push_back(BASE64_ALPHABET[(value >> 12) & 63]);
    text.push_back(at + 1 < bytes.size() ? BASE64_ALPHABET[(value >> 6) & 63] : '=');
    text.push_back(at + 2 < bytes.size() ? BASE64_ALPHABET[value & 63] : '=');
  }
  return text;
}

/** Base64 字符的值；不是 Base64 字符时为 -1。 */
int base64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

/** 解码 Base64；长度、字符与补位不合格时拒绝。 */
std::vector<std::uint8_t> decodeBase64(const std::string& text) {
  if (text.size() % 4 != 0) invalid(tr("state.machine 不是 Base64"));
  std::vector<std::uint8_t> bytes;
  bytes.reserve(text.size() / 4 * 3);
  for (std::size_t at = 0; at < text.size(); at += 4) {
    const int a = base64Value(text[at]);
    const int b = base64Value(text[at + 1]);
    const bool pad2 = text[at + 2] == '=';
    const bool pad1 = text[at + 3] == '=';
    const int c = pad2 ? 0 : base64Value(text[at + 2]);
    const int d = pad1 ? 0 : base64Value(text[at + 3]);
    if (a < 0 || b < 0 || c < 0 || d < 0 || (pad2 && !pad1) || ((pad2 || pad1) && at + 4 != text.size())) invalid(tr("state.machine 不是 Base64"));
    const std::uint32_t value = (static_cast<std::uint32_t>(a) << 18) | (static_cast<std::uint32_t>(b) << 12) |
                                (static_cast<std::uint32_t>(c) << 6) | static_cast<std::uint32_t>(d);
    bytes.push_back(static_cast<std::uint8_t>(value >> 16));
    if (!pad2) bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    if (!pad1) bytes.push_back(static_cast<std::uint8_t>(value));
  }
  if (bytes.size() > MAX_STATE_BYTES) invalid(tr("初始状态超过大小上限"));
  return bytes;
}

json encodeEvent(const rt::MovieEvent& event) {
  json item{{"f", event.frame}};
  if (event.pad) {
    item["kind"] = "pad";
    item["port"] = event.port;
    item["buttons"] = event.buttons;
  } else if (const auto* key = std::get_if<hw::KeyInput>(&event.input)) {
    item["kind"] = "key";
    item["code"] = key->code;
    item["down"] = key->down;
  } else if (const auto* mouse = std::get_if<hw::MouseInput>(&event.input)) {
    item["kind"] = "mouse";
    item["action"] = mouseKindName(mouse->kind);
    item["x"] = mouse->x;
    item["y"] = mouse->y;
    item["dx"] = mouse->dx;
    item["dy"] = mouse->dy;
    item["buttons"] = mouse->buttons;
    item["wheel"] = mouse->wheel;
  } else if (const auto* pad = std::get_if<hw::GamepadInput>(&event.input)) {
    item["kind"] = "gamepad";
    item["index"] = pad->index;
    item["connected"] = pad->connected;
    item["buttons"] = pad->buttons;
    item["axes"] = pad->axes;
    item["id"] = pad->id;
  }
  return item;
}

rt::MovieEvent decodeEvent(const json& item) {
  if (!item.is_object()) invalid(tr("events 里的每一项都要是对象"));
  rt::MovieEvent event;
  if (!item.contains("f") || !item["f"].is_number_unsigned()) invalid(tr("每条记录都要有非负整数 f（帧号）"));
  event.frame = item["f"].get<std::uint64_t>();
  const std::string kind = item.value("kind", std::string());
  if (kind == "pad") {
    if (!item.contains("port") || !item["port"].is_number_unsigned() || !item.contains("buttons") || !item["buttons"].is_number_unsigned()) invalid(tr("pad 记录要有 port 与 buttons"));
    const auto port = item["port"].get<std::uint64_t>();
    const auto buttons = item["buttons"].get<std::uint64_t>();
    if (port > 7 || buttons > 255) invalid(tr("pad 记录的 port 要在 0 到 7，buttons 要在 0 到 255"));
    event.pad = true;
    event.port = static_cast<unsigned>(port);
    event.buttons = static_cast<std::uint8_t>(buttons);
  } else if (kind == "key") {
    if (!item.contains("code") || !item["code"].is_string() || !item.contains("down") || !item["down"].is_boolean()) invalid(tr("key 记录要有 code 与 down"));
    event.input = hw::KeyInput{item["code"].get<std::string>(), item["down"].get<bool>()};
  } else if (kind == "mouse") {
    hw::MouseInput mouse;
    mouse.kind = mouseKindOf(item.value("action", std::string()));
    mouse.x = item.value("x", 0.0);
    mouse.y = item.value("y", 0.0);
    mouse.dx = item.value("dx", 0.0);
    mouse.dy = item.value("dy", 0.0);
    mouse.buttons = static_cast<std::uint8_t>(std::min<std::uint64_t>(item.value("buttons", 0ULL), 255));
    mouse.wheel = item.value("wheel", 0.0);
    event.input = mouse;
  } else if (kind == "gamepad") {
    hw::GamepadInput pad;
    pad.index = static_cast<std::uint8_t>(std::min<std::uint64_t>(item.value("index", 0ULL), 255));
    pad.connected = item.value("connected", false);
    if (item.contains("buttons")) pad.buttons = item["buttons"].get<std::vector<bool>>();
    if (item.contains("axes")) pad.axes = item["axes"].get<std::vector<double>>();
    pad.id = item.value("id", std::string());
    event.input = std::move(pad);
  } else {
    invalid(tr("记录的 kind 不认识：") + kind);
  }
  return event;
}

/** 解码录制起点；字段类型、制式与大小都要合格。 */
rt::StateData decodeState(const json& value) {
  if (!value.is_object()) invalid(tr("state 要是对象"));
  if (!value.contains("machine") || !value["machine"].is_string() || !value.contains("frame") || !value["frame"].is_number_unsigned() ||
      !value.contains("region") || !value["region"].is_string()) {
    invalid(tr("state 要有 machine、frame 与 region"));
  }
  const std::string region = value["region"].get<std::string>();
  if (!region.empty() && region != "auto" && region != "ntsc" && region != "pal" && region != "dendy") invalid(tr("state.region 不认识"));
  return rt::StateData{decodeBase64(value["machine"].get<std::string>()), value["frame"].get<std::uint64_t>(), region};
}

}  // namespace

std::vector<std::uint8_t> JsonMovieCodec::encode(const rt::MovieData& movie) const {
  json events = json::array();
  for (const rt::MovieEvent& event : movie.events) events.push_back(encodeEvent(event));
  json root{{"format", FORMAT_NAME}, {"version", FORMAT_VERSION}, {"frames", movie.frames}, {"events", std::move(events)}, {"identity", movie.identity}};
  if (movie.initialState.has_value()) {
    root["state"] = {{"machine", encodeBase64(movie.initialState->machine)}, {"frame", movie.initialState->frame}, {"region", movie.initialState->region}};
  }
  const std::string text = root.dump(1);
  return std::vector<std::uint8_t>(text.begin(), text.end());
}

rt::MovieData JsonMovieCodec::decode(std::span<const std::uint8_t> bytes) const {
  json root;
  try {
    root = json::parse(bytes.begin(), bytes.end());
  } catch (const json::exception&) {
    invalid(tr("不是 JSON 文本"));
  }
  if (!root.is_object()) invalid(tr("不是 Ember 录像文件"));
  const auto format = root.find("format");
  if (format == root.end() || !format->is_string() || format->get<std::string>() != FORMAT_NAME) invalid(tr("不是 Ember 录像文件"));
  const auto version = root.find("version");
  if (version == root.end() || !version->is_number_integer() || (version->get<int>() != 1 && version->get<int>() != FORMAT_VERSION)) invalid(tr("不认识的版本"));
  if (!root.contains("frames") || !root["frames"].is_number_unsigned() || !root.contains("events") || !root["events"].is_array()) invalid(tr("要有非负整数 frames 与数组 events"));
  rt::MovieData movie;
  movie.frames = root["frames"].get<std::uint64_t>();
  if (root["events"].size() > rt::MOVIE_MAX_EVENTS) invalid(tr("记录数超过上限"));
  try {
    for (const json& item : root["events"]) movie.events.push_back(decodeEvent(item));
    if (root.contains("identity")) {
      if (!root["identity"].is_string() || root["identity"].get<std::string>().size() > 512) invalid(tr("identity 要是不超过 512 个字符的文字"));
      movie.identity = root["identity"].get<std::string>();
    }
    if (root.contains("state")) movie.initialState = decodeState(root["state"]);
  } catch (const json::exception&) {
    invalid(tr("记录或初始状态里有类型不对的字段"));
  }
  std::stable_sort(movie.events.begin(), movie.events.end(), [](const rt::MovieEvent& left, const rt::MovieEvent& right) { return left.frame < right.frame; });
  return movie;
}

}  // namespace ember::infra::movie
