#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ac4 {
using Bytes = std::span<const uint8_t>;
enum class Error { truncated, malformed, limit, unsupported, crc, badSync, container,
                   syncConflict, stereoDescription, dialogueAngle, range };
struct Sync {
    unsigned header, length, total;
    bool protectedByCRC;
};
struct Slice {
    unsigned offset, size;
};
enum class Kind { channel, ajoc, object };
enum class Anchor : uint8_t {
    Left,Right,Center,Lfe,SideLeft,SideRight,BackLeft,BackRight,
    TopFrontLeft,TopFrontRight,TopSideLeft,TopSideRight,TopBackLeft,TopBackRight,
    WideLeft,WideRight,Lfe2,Dynamic,Isf,
    ScreenLeft,ScreenRight,TopCenter,TopFrontCenter,TopBackCenter,
    BottomFrontLeft,BottomFrontRight,BottomFrontCenter,BackCenter
};
struct Assignment {
    std::vector<Anchor> speakers;
    std::optional<unsigned> isf;
    bool bed{},continuation{},reserved{};
    bool operator==(const Assignment&) const = default;
};
struct ObjectTrack {
    Anchor anchor{};
    unsigned element{},signal{},ordinal{};
    std::optional<unsigned> isf;
    bool coupled{};
    bool low() const {return anchor==Anchor::Lfe || anchor==Anchor::Lfe2;}
    bool operator==(const ObjectTrack&) const = default;
};
struct Audio {
    Kind kind = Kind::channel;
    std::optional<unsigned> index, hsfIndex, bitrateIndex, channelMode, presence;
    unsigned ndot{}, sampleMultiplier{1}, version{};
    bool additionalBase{}, lfe{}, staticDownmix{};
    unsigned downmix{}, upmix{}, objects{};
    Assignment layout,core;
    std::optional<unsigned> commonBit;
};
struct Group {
    bool present{}, hsf{}, oamdIndependent{};
    std::optional<unsigned> oamd, classifier;
    std::vector<uint8_t> language;
    bool serialized{}, startsTag{};
    std::vector<Audio> audio;
};
std::vector<ObjectTrack> objectLayout(const Group&,bool core=false);
struct Presentation {
    std::optional<unsigned> config, id, metadata;
    unsigned version{}, compatibility{}, factor{1}, fraction{1};
    bool enabled{true}, multiPID{}, preVirtualized{}, alternative{}, independent{};
    std::vector<unsigned> groups, emdf;
};
struct Frame {
    std::optional<unsigned> program;
    std::vector<uint8_t> uuid;
    std::vector<Presentation> presentations;
    std::vector<Group> groups;
    unsigned version{}, sequence{}, baseHz{}, rate{}, internalSamples{}, samples{}, phase{};
    bool independent{}, sourceChange{};
    std::optional<unsigned> waitCode, brCode;
    unsigned tocBytes{}, leadingFill{}, trailingFill{};
    bool explicitSizes{};
    std::vector<Slice> streams;
};
// All offsets are relative to byte zero of the raw access unit. Errors throw Error.
// The previous frame, if supplied, determines continuity and splice phase.
Sync sync(Bytes input);
Frame parse(Bytes raw, const Frame* previous = nullptr);
}
