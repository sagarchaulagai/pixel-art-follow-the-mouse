#include "animation_loader.h"
#include "json_lite.h"
#include "resource.h"
#include "settings.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace dc {

namespace {

bool readTextFile(const std::filesystem::path& p, std::string& out) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    return true;
}

bool loadRcData(int resId, const void*& outPtr, size_t& outSize) {
    HMODULE mod = ::GetModuleHandleW(nullptr);
    HRSRC hrsrc = ::FindResourceW(mod, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hrsrc) return false;
    DWORD sz = ::SizeofResource(mod, hrsrc);
    if (sz == 0) return false;
    HGLOBAL hglob = ::LoadResource(mod, hrsrc);
    if (!hglob) return false;
    void* ptr = ::LockResource(hglob);
    if (!ptr) return false;
    outPtr = ptr;
    outSize = static_cast<size_t>(sz);
    return true;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

} // namespace

AnimationLoader::AnimationLoader() {
    buildFallbackBitmap();
}

void AnimationLoader::buildFallbackBitmap() {
    constexpr int kS = 32;
    fallbackBitmap_.width = kS;
    fallbackBitmap_.height = kS;
    fallbackBitmap_.pixels.assign(kS * kS * 4, 0);
    for (int y = 4; y < 28; ++y) {
        for (int x = 6; x < 26; ++x) {
            float dx = (x - 16.0f) / 10.0f;
            float dy = (y - 16.0f) / 12.0f;
            if (dx * dx + dy * dy <= 1.0f) {
                size_t idx = (static_cast<size_t>(y) * kS + x) * 4;
                // Soft lavender/white premultiplied circle fallback
                fallbackBitmap_.pixels[idx + 0] = 235; // B
                fallbackBitmap_.pixels[idx + 1] = 215; // G
                fallbackBitmap_.pixels[idx + 2] = 225; // R
                fallbackBitmap_.pixels[idx + 3] = 240; // A
            }
        }
    }
}

int AnimationLoader::resourceIdForAtlas(const std::string& atlasId) {
    if (atlasId == "character") return IDR_ATLAS_CHARACTER;
    if (atlasId == "dancing") return IDR_ATLAS_DANCING;
    if (atlasId == "drinking_boba") return IDR_ATLAS_DRINKING_BOBA;
    if (atlasId == "eating_martabak") return IDR_ATLAS_EATING_MARTABAK;
    if (atlasId == "neon_sprint") return IDR_ATLAS_NEON_SPRINT;
    if (atlasId == "pouting") return IDR_ATLAS_POUTING;
    return 0;
}

bool AnimationLoader::initialize(size_t cacheLimitBytes) {
    cacheLimitBytes_ = std::max<size_t>(cacheLimitBytes, 2u * 1024u * 1024u);
    atlases_.clear();
    clips_.clear();
    currentCachedBytes_ = 0;

    std::filesystem::path exeDir = std::filesystem::path(getCurrentExePath()).parent_path();
    std::error_code ec;
    std::filesystem::path cwd = std::filesystem::current_path(ec);

    // 1. Check external optimized assets folders (allows user customization & portable mode)
    const std::vector<std::filesystem::path> optimizedCandidates = {
        exeDir / L"assets" / L"animations.json",
        exeDir / L"assets_optimized" / L"animations.json",
        cwd / L"assets" / L"animations.json",
        cwd / L"assets_optimized" / L"animations.json",
        exeDir.parent_path() / L"assets_optimized" / L"animations.json",
    };

    for (const auto& candidate : optimizedCandidates) {
        if (std::filesystem::exists(candidate, ec) && loadOptimizedFromFile(candidate)) {
            return true;
        }
    }

    // 2. Embedded optimized assets (Single-Executable build)
    if (loadOptimizedFromEmbedded()) {
        return true;
    }

    // 3. Fallback: unified loader directly reading original raw manifests
    const std::vector<std::filesystem::path> rawDirs = {
        exeDir,
        cwd,
        exeDir.parent_path(),
    };
    for (const auto& dir : rawDirs) {
        if (std::filesystem::exists(dir / L"character_sprite.json", ec) &&
            loadRawManifestsFromDir(dir)) {
            return true;
        }
    }

    sourceDescription_ = "fallback_placeholder";
    return false;
}

bool AnimationLoader::loadOptimizedFromFile(const std::filesystem::path& manifestPath) {
    std::string text;
    if (!readTextFile(manifestPath, text)) return false;
    if (!parseOptimizedManifestJson(text, manifestPath.parent_path(), false)) return false;
    sourceDescription_ = "optimized_files";
    return true;
}

bool AnimationLoader::loadOptimizedFromEmbedded() {
    const void* ptr = nullptr;
    size_t sz = 0;
    if (!loadRcData(IDR_ANIMATIONS_JSON, ptr, sz)) return false;
    std::string text(static_cast<const char*>(ptr), sz);
    if (!parseOptimizedManifestJson(text, {}, true)) return false;
    sourceDescription_ = "embedded_rcdata";
    return true;
}

void AnimationLoader::populatePhaseIndices(AnimationClip& clip) {
    clip.accelIndices.clear();
    clip.mainIndices.clear();
    clip.decelIndices.clear();

    for (int i = 0; i < static_cast<int>(clip.frames.size()); ++i) {
        const auto& p = clip.frames[i].phase;
        if (p == "acceleration") {
            clip.accelIndices.push_back(i);
        } else if (p == "deceleration") {
            clip.decelIndices.push_back(i);
        } else if (!p.empty()) {
            clip.mainIndices.push_back(i);
        }
    }
}

bool AnimationLoader::parseOptimizedManifestJson(const std::string& jsonText,
                                                 const std::filesystem::path& baseDir,
                                                 bool embeddedMode) {
    auto parsed = parseJson(jsonText);
    if (!parsed || !parsed->isObject()) return false;

    const auto* atlasesVal = parsed->find("atlases");
    const auto* animsVal = parsed->find("animations");
    if (!atlasesVal || !atlasesVal->isObject() || !animsVal || !animsVal->isObject()) {
        return false;
    }

    if (const auto* cs = parsed->find("canonicalSize"); cs && cs->isNumber()) {
        canonicalSize_ = std::clamp(cs->asInt(128), 32, 512);
    }

    atlases_.clear();
    clips_.clear();

    for (const auto& [atlasId, aObj] : atlasesVal->asObject()) {
        if (!aObj.isObject()) continue;
        AtlasEntry entry;
        entry.id = atlasId;
        if (const auto* f = aObj.find("file"); f && f->isString()) {
            entry.filePath = baseDir / utf8ToWide(f->asString());
        }
        if (embeddedMode) {
            entry.resourceId = resourceIdForAtlas(atlasId);
        }
        if (const auto* w = aObj.find("width"); w && w->isNumber()) entry.expectedWidth = w->asInt();
        if (const auto* h = aObj.find("height"); h && h->isNumber()) entry.expectedHeight = h->asInt();
        atlases_.emplace(atlasId, std::move(entry));
    }

    for (const auto& [animName, cObj] : animsVal->asObject()) {
        if (!cObj.isObject()) continue;
        AnimationClip clip;
        clip.name = animName;
        if (const auto* a = cObj.find("atlas"); a && a->isString()) clip.atlasId = a->asString();
        if (const auto* fps = cObj.find("fps"); fps && fps->isNumber()) clip.fps = std::clamp(fps->asDouble(8.0), 0.5, 60.0);
        if (const auto* lp = cObj.find("loop"); lp && lp->isBool()) clip.loop = lp->asBool(true);
        if (const auto* d = cObj.find("direction"); d && d->isString()) clip.direction = d->asString();

        if (const auto* framesVal = cObj.find("frames"); framesVal && framesVal->isArray()) {
            for (const auto& fObj : framesVal->asArray()) {
                if (!fObj.isObject()) continue;
                FrameSpec fs;
                if (const auto* v = fObj.find("x")) fs.x = v->asInt();
                if (const auto* v = fObj.find("y")) fs.y = v->asInt();
                if (const auto* v = fObj.find("w")) fs.w = v->asInt();
                if (const auto* v = fObj.find("h")) fs.h = v->asInt();
                if (const auto* v = fObj.find("offsetX")) fs.offsetX = v->asInt();
                if (const auto* v = fObj.find("offsetY")) fs.offsetY = v->asInt();
                if (const auto* v = fObj.find("durationMs")) fs.durationMs = std::max(0, v->asInt());
                if (const auto* v = fObj.find("phase"); v && v->isString()) fs.phase = v->asString();
                if (fs.w > 0 && fs.h > 0) {
                    clip.frames.push_back(std::move(fs));
                }
            }
        }

        if (!clip.frames.empty() && atlases_.contains(clip.atlasId)) {
            populatePhaseIndices(clip);
            clips_.emplace(animName, std::move(clip));
        }
    }

    return !clips_.empty();
}

bool AnimationLoader::loadRawManifestsFromDir(const std::filesystem::path& dir) {
    struct RawPair {
        const char* id;
        const wchar_t* jsonFile;
        const wchar_t* pngFile;
        double defaultFps;
    };
    static constexpr RawPair kPairs[] = {
        {"character",       L"character_sprite.json",     L"character_sprite.png",     7.0},
        {"dancing",         L"dancing_sprite.json",       L"dancing_sprite.png",       10.0},
        {"drinking_boba",   L"drinking_boba_sprite.json", L"drinking_boba_sprite.png", 8.0},
        {"eating_martabak", L"eating_martabak.json",      L"eating_martabak.png",      8.0},
        {"neon_sprint",     L"neon_style_sprite.json",    L"neon_style_sprite.png",    14.0},
        {"pouting",         L"pouting_sprite.json",       L"pouting_sprite.png",       8.0},
    };

    atlases_.clear();
    clips_.clear();
    canonicalSize_ = 64;

    std::error_code ec;
    for (const auto& pair : kPairs) {
        auto jPath = dir / pair.jsonFile;
        auto pPath = dir / pair.pngFile;
        if (!std::filesystem::exists(jPath, ec) || !std::filesystem::exists(pPath, ec)) continue;

        std::string text;
        if (!readTextFile(jPath, text)) continue;
        auto parsed = parseJson(text);
        if (!parsed || !parsed->isObject()) continue;

        const auto* meta = parsed->find("meta");
        const auto* anims = parsed->find("animations");
        if (!meta || !meta->isObject() || !anims || !anims->isObject()) continue;

        AtlasEntry entry;
        entry.id = pair.id;
        entry.filePath = pPath;
        entry.isRawManifest = true;
        entry.rawMetaWidth = meta->find("sheet_width") ? meta->find("sheet_width")->asInt(512) : 512;
        entry.rawMetaHeight = meta->find("sheet_height") ? meta->find("sheet_height")->asInt(256) : 256;
        atlases_.emplace(pair.id, std::move(entry));

        double metaFps = meta->find("recommended_fps") ? meta->find("recommended_fps")->asDouble(pair.defaultFps) : pair.defaultFps;
        bool metaLoop = meta->find("loop") ? meta->find("loop")->asBool(true) : true;

        for (const auto& [animName, cObj] : anims->asObject()) {
            if (!cObj.isObject()) continue;
            AnimationClip clip;
            clip.name = animName;
            clip.atlasId = pair.id;
            clip.fps = metaFps;
            clip.loop = metaLoop;
            if (const auto* d = cObj.find("direction"); d && d->isString()) clip.direction = d->asString();
            if (const auto* framesVal = cObj.find("frames"); framesVal && framesVal->isArray()) {
                for (const auto& fObj : framesVal->asArray()) {
                    if (!fObj.isObject()) continue;
                    FrameSpec fs;
                    if (const auto* v = fObj.find("x")) fs.x = v->asInt();
                    if (const auto* v = fObj.find("y")) fs.y = v->asInt();
                    if (const auto* v = fObj.find("w")) fs.w = v->asInt();
                    if (const auto* v = fObj.find("h")) fs.h = v->asInt();
                    if (const auto* v = fObj.find("phase"); v && v->isString()) fs.phase = v->asString();
                    if (fs.w > 0 && fs.h > 0) clip.frames.push_back(std::move(fs));
                }
            }
            if (!clip.frames.empty()) {
                populatePhaseIndices(clip);
                clips_.emplace(animName, std::move(clip));
            }
        }
    }

    if (!clips_.empty()) {
        sourceDescription_ = "raw_original_manifests";
        return true;
    }
    return false;
}

void AnimationLoader::setCacheLimitBytes(size_t limitBytes) {
    cacheLimitBytes_ = std::max<size_t>(limitBytes, 2u * 1024u * 1024u);
    enforceCacheLimit({});
}

int AnimationLoader::loadedAtlasCount() const noexcept {
    int count = 0;
    for (const auto& [id, a] : atlases_) {
        if (a.loaded) ++count;
    }
    return count;
}

bool AnimationLoader::hasAnimation(const std::string& name) const {
    return clips_.contains(name);
}

const AnimationClip* AnimationLoader::getClip(const std::string& name) const {
    auto it = clips_.find(name);
    return (it != clips_.end()) ? &it->second : nullptr;
}

bool AnimationLoader::ensureAtlasLoaded(AtlasEntry& atlas) {
    if (atlas.loaded) {
        atlas.lastUsedTick = ++useCounter_;
        return true;
    }
    if (atlas.failed) return false;

    std::optional<DecodedBitmap> decoded;
    if (atlas.resourceId != 0) {
        const void* ptr = nullptr;
        size_t sz = 0;
        if (loadRcData(atlas.resourceId, ptr, sz)) {
            decoded = decodePngFromMemory(ptr, sz);
        }
    } else if (!atlas.filePath.empty()) {
        decoded = decodePngFromFile(atlas.filePath.wstring());
    }

    if (!decoded || !decoded->valid()) {
        atlas.failed = true;
        return false;
    }

    atlas.bitmap = std::move(*decoded);
    atlas.loaded = true;
    atlas.lastUsedTick = ++useCounter_;
    currentCachedBytes_ += atlas.bitmap.byteSize();

    enforceCacheLimit(atlas.id);
    return true;
}

void AnimationLoader::enforceCacheLimit(const std::string& pinnedAtlasId) {
    while (currentCachedBytes_ > cacheLimitBytes_) {
        AtlasEntry* victim = nullptr;
        for (auto& [id, entry] : atlases_) {
            if (!entry.loaded) continue;
            if (id == pinnedAtlasId) continue;
            if (!victim || entry.lastUsedTick < victim->lastUsedTick) {
                victim = &entry;
            }
        }
        if (!victim) break;
        currentCachedBytes_ -= victim->bitmap.byteSize();
        victim->bitmap.pixels.clear();
        victim->bitmap.pixels.shrink_to_fit();
        victim->bitmap.width = 0;
        victim->bitmap.height = 0;
        victim->loaded = false;
    }
}

void AnimationLoader::evictAll() {
    for (auto& [id, entry] : atlases_) {
        if (entry.loaded) {
            entry.bitmap.pixels.clear();
            entry.bitmap.pixels.shrink_to_fit();
            entry.bitmap.width = 0;
            entry.bitmap.height = 0;
            entry.loaded = false;
        }
    }
    currentCachedBytes_ = 0;
}

void AnimationLoader::evictUnusedExcept(const std::string& keepAtlasId) {
    for (auto& [id, entry] : atlases_) {
        if (entry.loaded && id != keepAtlasId) {
            currentCachedBytes_ -= entry.bitmap.byteSize();
            entry.bitmap.pixels.clear();
            entry.bitmap.pixels.shrink_to_fit();
            entry.bitmap.width = 0;
            entry.bitmap.height = 0;
            entry.loaded = false;
        }
    }
}

ResolvedFrame AnimationLoader::resolveFrame(const std::string& animName, int frameIndex) {
    auto tryResolve = [&](const std::string& name, int idx) -> std::optional<ResolvedFrame> {
        auto cit = clips_.find(name);
        if (cit == clips_.end() || cit->second.frames.empty()) return std::nullopt;
        const auto& clip = cit->second;
        auto ait = atlases_.find(clip.atlasId);
        if (ait == atlases_.end()) return std::nullopt;
        if (!ensureAtlasLoaded(ait->second)) return std::nullopt;

        const AtlasEntry& atlas = ait->second;
        int safeIdx = ((idx % static_cast<int>(clip.frames.size())) + static_cast<int>(clip.frames.size()))
                      % static_cast<int>(clip.frames.size());
        FrameSpec rect = clip.frames[safeIdx];

        if (atlas.isRawManifest && atlas.rawMetaWidth > 0 && atlas.rawMetaHeight > 0) {
            double sx = static_cast<double>(atlas.bitmap.width) / atlas.rawMetaWidth;
            double sy = static_cast<double>(atlas.bitmap.height) / atlas.rawMetaHeight;
            int x0 = static_cast<int>(std::lround(rect.x * sx));
            int y0 = static_cast<int>(std::lround(rect.y * sy));
            int x1 = static_cast<int>(std::lround((rect.x + rect.w) * sx));
            int y1 = static_cast<int>(std::lround((rect.y + rect.h) * sy));
            rect.x = x0;
            rect.y = y0;
            rect.w = std::max(1, x1 - x0);
            rect.h = std::max(1, y1 - y0);
            int maxDim = std::max(rect.w, rect.h);
            rect.offsetX = (maxDim - rect.w) / 2;
            rect.offsetY = (maxDim - rect.h);
            ResolvedFrame out;
            out.bitmap = &atlas.bitmap;
            out.rect = rect;
            out.canonicalSize = maxDim;
            // Clamp to bitmap boundaries
            out.rect.x = std::clamp(out.rect.x, 0, atlas.bitmap.width - 1);
            out.rect.y = std::clamp(out.rect.y, 0, atlas.bitmap.height - 1);
            out.rect.w = std::clamp(out.rect.w, 1, atlas.bitmap.width - out.rect.x);
            out.rect.h = std::clamp(out.rect.h, 1, atlas.bitmap.height - out.rect.y);
            return out;
        }

        // Clamp frame coordinates defensively against bitmap bounds
        rect.x = std::clamp(rect.x, 0, std::max(0, atlas.bitmap.width - 1));
        rect.y = std::clamp(rect.y, 0, std::max(0, atlas.bitmap.height - 1));
        rect.w = std::clamp(rect.w, 1, std::max(1, atlas.bitmap.width - rect.x));
        rect.h = std::clamp(rect.h, 1, std::max(1, atlas.bitmap.height - rect.y));

        ResolvedFrame out;
        out.bitmap = &atlas.bitmap;
        out.rect = rect;
        out.canonicalSize = canonicalSize_;
        return out;
    };

    if (auto res = tryResolve(animName, frameIndex)) return *res;
    if (animName != "idle_sitting") {
        if (auto res = tryResolve("idle_sitting", 0)) return *res;
    }

    // Last-resort built-in placeholder so the app never crashes even if all files are missing
    ResolvedFrame fb;
    fb.bitmap = &fallbackBitmap_;
    fb.rect = {0, 0, fallbackBitmap_.width, fallbackBitmap_.height, 0, 0, 0, {}};
    fb.canonicalSize = fallbackBitmap_.width;
    fb.isFallback = true;
    return fb;
}

std::vector<std::string> AnimationLoader::listAnimations() const {
    std::vector<std::string> names;
    names.reserve(clips_.size());
    for (const auto& [k, _] : clips_) names.push_back(k);
    std::sort(names.begin(), names.end());
    return names;
}

} // namespace dc
