#pragma once

#include "wic_loader.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace dc {

struct FrameSpec {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    int offsetX = 0;
    int offsetY = 0;
    int durationMs = 0;     // 0 means use clip FPS
    std::string phase;      // e.g. "acceleration", "sprint_1".."sprint_6", "deceleration"
};

struct AnimationClip {
    std::string name;
    std::string atlasId;
    double fps = 8.0;
    bool loop = true;
    std::string direction;
    std::vector<FrameSpec> frames;

    // Derived phase frame index ranges (populated from frame.phase if present)
    std::vector<int> accelIndices;
    std::vector<int> mainIndices;
    std::vector<int> decelIndices;
};

struct AtlasEntry {
    std::string id;
    std::filesystem::path filePath;
    int resourceId = 0;         // Non-zero when backed by embedded Win32 RCDATA
    int expectedWidth = 0;
    int expectedHeight = 0;
    bool isRawManifest = false; // True only when loaded from unoptimized original manifest
    int rawMetaWidth = 0;
    int rawMetaHeight = 0;

    DecodedBitmap bitmap;
    bool loaded = false;
    bool failed = false;
    uint64_t lastUsedTick = 0;
};

struct ResolvedFrame {
    const DecodedBitmap* bitmap = nullptr;
    FrameSpec rect{};
    int canonicalSize = 128;
    bool isFallback = false;
};

class AnimationLoader {
public:
    AnimationLoader();

    // Loads optimized manifest (file or embedded RCDATA) or falls back to original manifests.
    bool initialize(size_t cacheLimitBytes);

    void setCacheLimitBytes(size_t limitBytes);
    size_t cacheLimitBytes() const noexcept { return cacheLimitBytes_; }
    size_t currentCachedBytes() const noexcept { return currentCachedBytes_; }
    int loadedAtlasCount() const noexcept;
    int totalAnimationCount() const noexcept { return static_cast<int>(clips_.size()); }
    int canonicalSize() const noexcept { return canonicalSize_; }
    const std::string& assetSourceDescription() const noexcept { return sourceDescription_; }

    bool hasAnimation(const std::string& name) const;
    const AnimationClip* getClip(const std::string& name) const;

    // Resolves a clip frame, decoding its atlas on demand within the bounded LRU cache.
    ResolvedFrame resolveFrame(const std::string& animName, int frameIndex);

    // Evicts cached atlases to save memory (e.g. when hidden, locked, or sleeping).
    void evictAll();
    void evictUnusedExcept(const std::string& keepAtlasId);

    // Lists all loaded animation names (for diagnostics).
    std::vector<std::string> listAnimations() const;

private:
    bool loadOptimizedFromFile(const std::filesystem::path& manifestPath);
    bool loadOptimizedFromEmbedded();
    bool parseOptimizedManifestJson(const std::string& jsonText,
                                    const std::filesystem::path& baseDir,
                                    bool embeddedMode);
    bool loadRawManifestsFromDir(const std::filesystem::path& dir);

    bool ensureAtlasLoaded(AtlasEntry& atlas);
    void enforceCacheLimit(const std::string& pinnedAtlasId);
    void buildFallbackBitmap();
    void populatePhaseIndices(AnimationClip& clip);

    static int resourceIdForAtlas(const std::string& atlasId);

    int canonicalSize_ = 128;
    size_t cacheLimitBytes_ = 6u * 1024u * 1024u;
    size_t currentCachedBytes_ = 0;
    uint64_t useCounter_ = 0;
    std::string sourceDescription_ = "none";

    std::unordered_map<std::string, AtlasEntry> atlases_;
    std::unordered_map<std::string, AnimationClip> clips_;

    DecodedBitmap fallbackBitmap_;
};

} // namespace dc
