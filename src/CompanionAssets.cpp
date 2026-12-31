// The engine's asset side for the optional companion server
// (platform/companion.h, issue #384 P3b/P4a-UI). Nothing here is a recovered
// function and nothing is written to the game: every picture is decoded from
// the player's own data (and the HD pack's 4x overrides when installed) on
// the main thread, PNG-encoded into memory and cached by platform::companion.
// No game art is committed or shipped.
//
// GET /api/asset?type=bam[&frame=n]  one BAM frame (CVidCell FX path, HD .HDB)
// GET /api/asset?type=mos&crop=...   one MOS crop (CResMosaic, HD .HDM, mask)
// GET /api/asset?type=bmp            a portrait (HD 420x660, else CResBitmap)
// GET /api/asset?type=map            the active area map with real fog of war

#include "mfc.h"

#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CChitin.h"
#include "CGameArea.h"
#include "CInfGame.h"
#include "CInfinity.h"
#include "CResBitmap.h"
#include "CResCell.h"
#include "CResMosaic.h"
#include "CResWED.h"
#include "CScreenWorld.h"
#include "CVisibility.h"
#include "CVidBitmap.h"
#include "CVidCell.h"
#include "CVidInf.h"
#include "CVidMode.h"
#include "CVidMosaic.h"
#include "platform/companion.h"
#include "platform/png.h"
#include "platform/portraits.h"
#include "platform/ui_pack.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#undef min
#undef max

namespace {

struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint32_t> argb;
};

bool EncodeImage(const Image& image, std::vector<unsigned char>* png)
{
    if (!png || image.width <= 0 || image.height <= 0
        || image.argb.size() != static_cast<size_t>(image.width) * static_cast<size_t>(image.height))
        return false;
    png->clear();
    return platform::EncodePngRgba(image.argb.data(), image.width, image.height, image.width * 4, png) && !png->empty();
}

// ---------------------------------------------------------------------------
// BAM frames
// ---------------------------------------------------------------------------

bool SelectAbsoluteFrame(CVidCell& cell, int frameIndex)
{
    if (frameIndex < 0)
        return false;
    CResCell* res = cell.pRes;
    if (!res)
        return false;
    if (!res->Demand())
        return false;
    bool found = false;
    int sequence = 0;
    int local = 0;
    if (res->m_pFrameList && res->m_pSequences && res->m_pBamHeader) {
        const int sequences = res->m_pBamHeader->nSequences;
        for (int s = 0; s < sequences && !found; ++s) {
            const SHORT frames = res->m_pSequences[s].nFrames;
            const WORD start = res->m_pSequences[s].nStartingFrame;
            for (int f = 0; f < frames; ++f) {
                if (res->m_pFrameList[start + f] == frameIndex) {
                    sequence = s;
                    local = f;
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found && res->m_pBamHeader && frameIndex < res->m_pBamHeader->nFrames) {
        // A BAM whose frame list lacks it: render the absolute frame as
        // sequence 0's frame if the sequence has it.
        sequence = 0;
        local = frameIndex;
        found = true;
    }
    res->Release();
    if (!found)
        return false;
    cell.SequenceSet(static_cast<SHORT>(sequence));
    cell.FrameSet(static_cast<SHORT>(local));
    return true;
}

// Draw one frame of a BAM (frameIndex into its frame table) on the current
// video mode's FX surface and return it as ARGB pixels: the fill colour (the
// FX key) is transparent. A private 32-bit buffer is the fallback when the FX
// surface is not available (headless tests or a mode still being created).
bool RenderCellArgb(const std::string& name, int frameIndex, Image* out)
{
    if (!out || name.empty())
        return false;
    CChitin* chitin = g_pChitin;
    if (!chitin)
        return false;
    CVidMode* mode = chitin->GetCurrentVideoMode();
    if (!mode)
        return false;
    if (chitin->cVideo.m_bIs3dAccelerated || chitin->cVideo.m_nBpp != 32)
        return false;

    CVidCell cell;
    cell.SetResRef(CResRef(name.c_str()), FALSE, TRUE, FALSE);
    if (cell.pRes == NULL)
        return false;
    if (!SelectAbsoluteFrame(cell, frameIndex))
        return false;
    CSize size;
    if (!cell.GetCurrentFrameSize(size, FALSE) || size.cx <= 0 || size.cy <= 0)
        return false;
    if (size.cx > CVIDINF_FX_WIDTH || size.cy > CVIDINF_FX_HEIGHT)
        return false;
    CPoint center;
    if (!cell.GetCurrentCenterPoint(center, FALSE))
        return false;

    const int width = size.cx;
    const int height = size.cy;
    const DWORD key = static_cast<DWORD>(mode->field_24) & 0xFFFFFFu;
    std::vector<uint32_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), key);
    bool rendered = false;

    const bool canFx = mode->GetType() == 0
        && mode->pSurfaces != NULL
        && mode->GetNumSurfaces() > CVIDINF_SURFACE_2
        && mode->pSurfaces[CVIDINF_SURFACE_2] != NULL;
    if (canFx) {
        CVidInf* vid = static_cast<CVidInf*>(mode);
        CRect rFX(0, 0, width, height);
        CPoint ptReference(0, 0);
        if (vid->FXPrep(rFX, CVIDCELL_FXPREP_CLEARFILL, rFX.TopLeft(), ptReference, rFX)
            && vid->FXLock(rFX, 0)) {
            if (cell.pRes != NULL) {
                cell.pRes->Demand();
                cell.RealizePalette(1);
                rendered = vid->FXRender(&cell, center.x, center.y, rFX, TRUE, 0) != FALSE;
                cell.pRes->Release();
            }
            vid->FXUnlock(0, NULL, CPoint(0, 0));
            if (rendered) {
                INT surface = -1;
                if (!vid->GetFXSurface(surface, 0))
                    return false;
                DDSURFACEDESC desc;
                std::memset(&desc, 0, sizeof(desc));
                desc.dwSize = sizeof(desc);
                if (!vid->LockSurface(static_cast<UINT>(surface), &desc, rFX))
                    return false;
                for (int y = 0; y < height; ++y) {
                    const DWORD* src = reinterpret_cast<const DWORD*>(
                        reinterpret_cast<const BYTE*>(desc.lpSurface) + static_cast<size_t>(y) * static_cast<size_t>(desc.lPitch));
                    uint32_t* dst = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(width);
                    for (int x = 0; x < width; ++x)
                        dst[x] = static_cast<uint32_t>(src[x]) & 0xFFFFFFu;
                }
                vid->UnLockSurface(static_cast<UINT>(surface), desc.lpSurface);
                rendered = true;
            }
        }
    }

    if (!rendered) {
        // Private 32-bit buffer through the same CVidCell renderer, when the
        // active video mode has no FX surface to lend.
        for (uint32_t& pixel : pixels)
            pixel = key;
        if (cell.pRes != NULL) {
            cell.pRes->Demand();
            cell.RealizePalette(1);
            rendered = cell.Render(reinterpret_cast<WORD*>(pixels.data()), static_cast<LONG>(width * 4),
                            center.x, center.y, 0, 0)
                != FALSE;
            cell.pRes->Release();
        }
    }

    if (!rendered)
        return false;

    out->width = width;
    out->height = height;
    out->argb.assign(pixels.size(), 0);
    for (size_t i = 0; i < pixels.size(); ++i) {
        const uint32_t pixel = pixels[i] & 0xFFFFFFu;
        if (pixel == key)
            continue; // transparent
        out->argb[i] = 0xFF000000u | pixel;
    }
    return true;
}

bool DecodeBamImage(const platform::companion::AssetRequest& request, Image* out, bool* hdUsed)
{
    if (hdUsed)
        *hdUsed = false;
    Image base;
    if (!RenderCellArgb(request.name, request.frame, &base))
        return false;
    // HD pack's 4x frame, when installed and still the same piece (CRC).
    if (platform::ui_pack::Available() && platform::ui_pack::Has(platform::ui_pack::Kind::Cell, request.name)) {
        platform::ui_pack::Piece piece;
        if (platform::ui_pack::Find(platform::ui_pack::Kind::Cell, request.name, request.frame, &piece)
            && piece.width == base.width && piece.height == base.height
            && piece.check == platform::ui_pack::Check(base.argb)) {
            const auto picture = platform::ui_pack::Load(platform::ui_pack::Kind::Cell, request.name, request.frame);
            if (picture && picture->pixels.size() == static_cast<size_t>(base.width) * base.height * 16) {
                out->width = base.width * platform::ui_pack::kScale;
                out->height = base.height * platform::ui_pack::kScale;
                out->argb.assign(picture->pixels.begin(), picture->pixels.end());
                if (hdUsed)
                    *hdUsed = true;
                return true;
            }
        }
    }
    *out = base;
    return true;
}

// ---------------------------------------------------------------------------
// MOS panels (1x CResMosaic or 4x HD .HDM tiles)
// ---------------------------------------------------------------------------

struct MosaicImage {
    Image image;
    int baseWidth = 0;
    int baseHeight = 0;
    int scale = 1;
};

bool DecodeMosaicImage(const std::string& name, MosaicImage* out, bool* hdUsed)
{
    if (hdUsed)
        *hdUsed = false;
    if (!g_pChitin)
        return false;
    CVidMosaic mosaic;
    mosaic.SetResRef(CResRef(name.c_str()), FALSE, TRUE);
    CResMosaic* res = mosaic.pRes;
    if (!res)
        return false;
    if (!res->Demand())
        return false;
    if (!res->m_pHeader || res->m_pHeader->nWidth == 0 || res->m_pHeader->nHeight == 0
        || res->m_pHeader->nTileSize == 0 || res->m_pHeader->nXTiles == 0 || res->m_pHeader->nYTiles == 0) {
        res->Release();
        return false;
    }
    const int width = res->m_pHeader->nWidth;
    const int height = res->m_pHeader->nHeight;
    const int tileSize = res->m_pHeader->nTileSize;
    const int across = res->m_pHeader->nXTiles;
    const int down = res->m_pHeader->nYTiles;
    if (width > 8192 || height > 8192 || across * down > 65536 || static_cast<long long>(width) * height > 64ll * 1024 * 1024) {
        res->Release();
        return false;
    }
    Image base;
    base.width = width;
    base.height = height;
    base.argb.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    for (int ty = 0; ty < down; ++ty) {
        for (int tx = 0; tx < across; ++tx) {
            const int tile = ty * across + tx;
            const int tileWidth = std::min(tileSize, width - tx * tileSize);
            const int tileHeight = std::min(tileSize, height - ty * tileSize);
            if (tileWidth <= 0 || tileHeight <= 0)
                continue;
            RGBQUAD* palette = res->GetTilePalette(static_cast<UINT>(tile));
            BYTE* data = res->GetTileData(static_cast<UINT>(tile), FALSE);
            if (!palette || !data)
                continue;
            for (int y = 0; y < tileHeight; ++y) {
                uint32_t* dst = base.argb.data() + static_cast<size_t>(ty * tileSize + y) * static_cast<size_t>(width) + static_cast<size_t>(tx * tileSize);
                const BYTE* src = data + static_cast<size_t>(y) * static_cast<size_t>(tileWidth);
                for (int x = 0; x < tileWidth; ++x) {
                    const RGBQUAD& c = palette[src[x]];
                    const uint32_t rgb = static_cast<uint32_t>(c.rgbRed) << 16 | static_cast<uint32_t>(c.rgbGreen) << 8 | c.rgbBlue;
                    dst[x] = rgb == 0x00FF00u ? 0u : 0xFF000000u | rgb;
                }
            }
        }
    }

    bool hd = false;
    Image fine;
    if (platform::ui_pack::Available() && platform::ui_pack::Has(platform::ui_pack::Kind::Mosaic, name)) {
        std::vector<std::shared_ptr<const platform::ui_pack::Picture>> pictures;
        pictures.reserve(static_cast<size_t>(across) * static_cast<size_t>(down));
        bool ok = true;
        for (int tile = 0; tile < across * down && ok; ++tile) {
            const int tx = tile % across;
            const int ty = tile / across;
            const int tileWidth = std::min(tileSize, width - tx * tileSize);
            const int tileHeight = std::min(tileSize, height - ty * tileSize);
            platform::ui_pack::Piece piece;
            if (!platform::ui_pack::Find(platform::ui_pack::Kind::Mosaic, name, tile, &piece)
                || piece.width != tileWidth || piece.height != tileHeight) {
                ok = false;
                break;
            }
            std::vector<uint32_t> tilePixels(static_cast<size_t>(tileWidth) * static_cast<size_t>(tileHeight));
            for (int y = 0; y < tileHeight; ++y) {
                const uint32_t* src = base.argb.data() + static_cast<size_t>(ty * tileSize + y) * static_cast<size_t>(width) + static_cast<size_t>(tx * tileSize);
                std::copy_n(src, tileWidth, tilePixels.data() + static_cast<size_t>(y) * static_cast<size_t>(tileWidth));
            }
            if (platform::ui_pack::Check(tilePixels) != piece.check) {
                ok = false;
                break;
            }
            auto picture = platform::ui_pack::Load(platform::ui_pack::Kind::Mosaic, name, tile);
            if (!picture || picture->pixels.size() != static_cast<size_t>(tileWidth) * tileHeight * 16) {
                ok = false;
                break;
            }
            pictures.push_back(std::move(picture));
        }
        if (ok) {
            const int k = platform::ui_pack::kScale;
            fine.width = width * k;
            fine.height = height * k;
            fine.argb.assign(static_cast<size_t>(fine.width) * static_cast<size_t>(fine.height), 0);
            for (int tile = 0; tile < across * down; ++tile) {
                const auto& picture = pictures[static_cast<size_t>(tile)];
                const int tx = tile % across;
                const int ty = tile / across;
                const int pieceWidth = picture->width * k;
                const int pieceHeight = picture->height * k;
                for (int y = 0; y < pieceHeight; ++y) {
                    uint32_t* dst = fine.argb.data() + static_cast<size_t>(ty * tileSize * k + y) * static_cast<size_t>(fine.width) + static_cast<size_t>(tx * tileSize * k);
                    const uint32_t* src = picture->pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(pieceWidth);
                    std::copy_n(src, pieceWidth, dst);
                }
            }
            hd = true;
        }
    }
    res->Release();

    out->baseWidth = width;
    out->baseHeight = height;
    if (hd) {
        out->image = std::move(fine);
        out->scale = platform::ui_pack::kScale;
    } else {
        out->image = std::move(base);
        out->scale = 1;
    }
    if (hdUsed)
        *hdUsed = hd;
    return true;
}

// ---------------------------------------------------------------------------
// Portraits (BMP)
// ---------------------------------------------------------------------------

bool DecodePortraitImage(const std::string& name, Image* out, bool* hdUsed)
{
    if (hdUsed)
        *hdUsed = false;
    std::vector<std::string> candidates;
    const bool hasSuffix = name.size() >= 2 && name[name.size() - 2] == '_'
        && (name.back() == 'L' || name.back() == 'S');
    if (hasSuffix) {
        candidates.push_back(name);
    } else {
        if (name.size() + 2 <= 8)
            candidates.push_back(name + "_L");
        candidates.push_back(name);
        if (name.size() + 2 <= 8)
            candidates.push_back(name + "_S");
    }
    if (platform::portraits::Available()) {
        for (const std::string& candidate : candidates) {
            if (!platform::portraits::Has(candidate))
                continue;
            std::vector<uint32_t> xrgb;
            if (!platform::portraits::Read(candidate, &xrgb))
                continue;
            const bool small = platform::portraits::Small(candidate);
            const int width = small ? platform::portraits::kSmall.width : platform::portraits::kLarge.width;
            const int height = small ? platform::portraits::kSmall.height : platform::portraits::kLarge.height;
            if (xrgb.size() != static_cast<size_t>(width) * height)
                continue;
            out->width = width;
            out->height = height;
            out->argb.resize(xrgb.size());
            for (size_t i = 0; i < xrgb.size(); ++i)
                out->argb[i] = 0xFF000000u | (xrgb[i] & 0xFFFFFFu);
            if (hdUsed)
                *hdUsed = true;
            return true;
        }
    }
    if (!g_pChitin)
        return false;
    for (const std::string& candidate : candidates) {
        if (candidate.empty() || candidate.size() > 8)
            continue;
        CVidBitmap bitmap;
        bitmap.SetResRef(CResRef(candidate.c_str()), FALSE, TRUE);
        CResBitmap* res = bitmap.pRes;
        if (!res)
            continue;
        if (!res->Demand())
            continue;
        CSize size;
        bitmap.GetImageDimensions(size, TRUE);
        bool ok = size.cx > 0 && size.cy > 0 && size.cx <= 8192 && size.cy <= 8192;
        std::vector<uint32_t> pixels;
        if (ok) {
            pixels.resize(static_cast<size_t>(size.cx) * static_cast<size_t>(size.cy));
            for (int y = 0; y < size.cy && ok; ++y) {
                for (int x = 0; x < size.cx; ++x) {
                    RGBQUAD color;
                    if (!bitmap.GetPixelColor(color, x, y, TRUE)) {
                        ok = false;
                        break;
                    }
                    pixels[static_cast<size_t>(y) * static_cast<size_t>(size.cx) + static_cast<size_t>(x)] = 0xFF000000u
                        | static_cast<uint32_t>(color.rgbRed) << 16 | static_cast<uint32_t>(color.rgbGreen) << 8 | color.rgbBlue;
                }
            }
        }
        res->Release();
        if (!ok)
            continue;
        out->width = size.cx;
        out->height = size.cy;
        out->argb = std::move(pixels);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Cropping and alpha masks
// ---------------------------------------------------------------------------

bool CropImage(const Image& source, int x, int y, int width, int height, Image* out)
{
    if (width <= 0 || height <= 0 || x >= source.width || y >= source.height)
        return false;
    width = std::min(width, source.width - x);
    height = std::min(height, source.height - y);
    if (width <= 0 || height <= 0)
        return false;
    out->width = width;
    out->height = height;
    out->argb.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (int row = 0; row < height; ++row) {
        const uint32_t* src = source.argb.data() + static_cast<size_t>(y + row) * static_cast<size_t>(source.width) + static_cast<size_t>(x);
        std::copy_n(src, width, out->argb.data() + static_cast<size_t>(row) * static_cast<size_t>(width));
    }
    return true;
}

void ApplyMask(Image* image, const std::string& mask)
{
    if (!image || mask.empty() || image->width <= 0 || image->height <= 0)
        return;
    const double cx = image->width * 0.5;
    const double cy = image->height * 0.5;
    // The oval buttons are cut from MOS slices whose crop box still carries
    // stone/background corners just outside the drawn ellipse. Inset the oval
    // mask ~4-5% so zero corner pixels survive (the CSS ellipse matches 46%/45%).
    const bool oval = mask != "circle";
    const double rx = (oval ? image->width * 0.46 : std::min(image->width, image->height) * 0.5);
    const double ry = (oval ? image->height * 0.45 : std::min(image->width, image->height) * 0.5);
    if (rx <= 0 || ry <= 0)
        return;
    const double minR = std::min(rx, ry);
    for (int y = 0; y < image->height; ++y) {
        for (int x = 0; x < image->width; ++x) {
            const double dx = (x + 0.5 - cx) / rx;
            const double dy = (y + 0.5 - cy) / ry;
            const double norm = std::sqrt(dx * dx + dy * dy);
            // Signed distance to the ellipse boundary, roughly in pixels.
            const double distance = (1.0 - norm) * minR;
            const double coverage = std::clamp(distance + 0.5, 0.0, 1.0);
            uint32_t& pixel = image->argb[static_cast<size_t>(y) * static_cast<size_t>(image->width) + static_cast<size_t>(x)];
            const uint32_t alpha = static_cast<uint32_t>(std::lround(((pixel >> 24) & 0xFF) * coverage));
            pixel = alpha == 0 ? 0u : (pixel & 0x00FFFFFFu) | alpha << 24;
        }
    }
}

// ---------------------------------------------------------------------------
// Area map + real Fog of War
// ---------------------------------------------------------------------------

// Read-only like the rest of this file: DecodeMapRequest only reads the active
// area's map resource refs and m_visibility, and every read of the live
// visibility mask (m_pMap, ExploredHash, GetSubTileCode, IsTileExplored) runs
// under CVisibilityMap::m_critSect, the same lock CVisibilityMap::GetTileCode
// takes. Nothing here mutates engine state. It still runs on the main thread
// from companion::Pump's asset path, never on the AI thread.

// Unmasked minimap RGB, decoded once per area (two entries cover a quick
// area hop without unbounded memory). Only the live Fog-of-War overlay is
// recomputed on each request, never the base mosaic.
struct MapBaseEntry {
    std::string name;
    MosaicImage mosaic;
};
std::vector<MapBaseEntry> g_mapBases;

const MosaicImage* GetMapBase(const std::string& mapName)
{
    for (const MapBaseEntry& entry : g_mapBases) {
        if (entry.name == mapName)
            return &entry.mosaic;
    }
    MapBaseEntry entry;
    entry.name = mapName;
    if (!DecodeMosaicImage(mapName, &entry.mosaic, nullptr))
        return nullptr;
    if (g_mapBases.size() >= 2)
        g_mapBases.erase(g_mapBases.begin());
    g_mapBases.push_back(std::move(entry));
    return &g_mapBases.back().mosaic;
}

struct MapCacheKey {
    std::string mapName;
    uintptr_t area = 0;
    uint64_t explored = 0;
    int visWidth = 0;
    int visHeight = 0;
    bool hd = false;
    bool operator==(const MapCacheKey& other) const
    {
        return mapName == other.mapName && area == other.area && explored == other.explored
            && visWidth == other.visWidth && visHeight == other.visHeight && hd == other.hd;
    }
};

MapCacheKey g_mapResultKey;
bool g_mapResultValid = false;
std::vector<unsigned char> g_mapResultPng;
// The fog-of-war black mask cached by (mapName, area, explored hash): the
// full baseW x baseH mask loop runs only when the explored hash changes
// without a cached match.
MapCacheKey g_mapBlackKey;
bool g_mapBlackValid = false;
std::vector<unsigned char> g_mapBlack;

uint64_t ExploredHash(const CVisibilityMap& visibility)
{
    uint64_t hash = 1469598103934665603ull;
    auto mix = [&hash](uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ull;
    };
    mix(static_cast<uint64_t>(visibility.m_nWidth));
    mix(static_cast<uint64_t>(visibility.m_nHeight));
    for (LONG i = 0; i < visibility.m_nMapSize; ++i)
        mix((visibility.m_pMap[i] & CVisibilityMap::EXPLORED_FLAG) ? 1ull : 0ull);
    return hash;
}

bool DecodeMapPng(const std::string& mapName, CGameArea* area, std::vector<unsigned char>* png)
{
    if (!png || !area)
        return false;
    CVisibilityMap& visibility = area->m_visibility;
    if (!visibility.m_pMap || visibility.m_nWidth <= 0 || visibility.m_nHeight <= 0 || visibility.m_nMapSize <= 0)
        return false;

    const bool hd = platform::ui_pack::Available()
        && platform::ui_pack::Has(platform::ui_pack::Kind::Mosaic, mapName);
    MapCacheKey probe;
    probe.mapName = mapName;
    probe.area = reinterpret_cast<uintptr_t>(area);
    probe.visWidth = visibility.m_nWidth;
    probe.visHeight = visibility.m_nHeight;
    probe.hd = hd;
    {
        CSingleLock mapLock(&visibility.m_critSect, TRUE);
        probe.explored = ExploredHash(visibility);
    }
    if (g_mapResultValid && g_mapResultKey == probe && !g_mapResultPng.empty()) {
        *png = g_mapResultPng;
        return true;
    }

    const MosaicImage* base = GetMapBase(mapName);
    if (!base)
        return false;
    const int baseW = base->baseWidth;
    const int baseH = base->baseHeight;
    if (baseW <= 0 || baseH <= 0)
        return false;

    MapCacheKey key = probe;
    {
        CSingleLock mapLock(&visibility.m_critSect, TRUE);
        // Re-hash under the same lock that snapshots the mask, so the cached
        // PNG and black mask always match the explored bits they were built
        // from.
        key.explored = ExploredHash(visibility);
        MapCacheKey blackKey = key;
        if (g_mapBlackValid && g_mapBlackKey == blackKey
            && g_mapBlack.size() == static_cast<size_t>(baseW) * static_cast<size_t>(baseH)) {
            // Cache hit: reuse the black mask for this explored hash.
        } else {
            std::vector<unsigned char> black(static_cast<size_t>(baseW) * static_cast<size_t>(baseH), 1);
            for (int y = 0; y < baseH; ++y) {
                for (int x = 0; x < baseW; ++x) {
                    const int tileX = x / 4;
                    const int tileY = y / 4;
                    if (tileX >= visibility.m_nWidth || tileY >= visibility.m_nHeight)
                        continue; // outside the explored map: black
                    const LONG tile = static_cast<LONG>(tileY) * visibility.m_nWidth + tileX;
                    int code = visibility.GetSubTileCode(tile) & 0xF;
                    if (code == 15 && visibility.IsTileExplored(tile))
                        code = 0;
                    const int row = y % 4;
                    const int col = x % 4;
                    bool isBlack = false;
                    switch (code) {
                    case 7:
                        isBlack = col <= row;
                        break;
                    case 11:
                        isBlack = row + col < 4;
                        break;
                    case 13:
                        isBlack = col >= row;
                        break;
                    case 14:
                        isBlack = row + col > 3;
                        break;
                    case 15:
                        isBlack = true;
                        break;
                    default:
                        break;
                    }
                    black[static_cast<size_t>(y) * static_cast<size_t>(baseW) + static_cast<size_t>(x)] = isBlack ? 1 : 0;
                }
            }
            g_mapBlackKey = blackKey;
            g_mapBlack = std::move(black);
            g_mapBlackValid = true;
        }
    }
    const std::vector<unsigned char>& black = g_mapBlack;

    Image image = base->image;
    const int scale = base->scale > 0 ? base->scale : 1;
    for (int y = 0; y < image.height; ++y) {
        const int by = y / scale;
        if (by >= baseH)
            continue;
        for (int x = 0; x < image.width; ++x) {
            const int bx = x / scale;
            if (bx >= baseW)
                continue;
            if (black[static_cast<size_t>(by) * static_cast<size_t>(baseW) + static_cast<size_t>(bx)])
                image.argb[static_cast<size_t>(y) * static_cast<size_t>(image.width) + static_cast<size_t>(x)] = 0xFF030103u;
        }
    }
    std::vector<unsigned char> encoded;
    if (!EncodeImage(image, &encoded) || encoded.empty())
        return false;
    g_mapResultKey = key;
    g_mapResultPng = std::move(encoded);
    g_mapResultValid = true;
    *png = g_mapResultPng;
    return true;
}

bool DecodeMapRequest(std::vector<unsigned char>* png)
{
    if (!png || !g_pBaldurChitin || !g_pChitin)
        return false;
    CBaldurChitin* chitin = g_pBaldurChitin;
    CBaldurEngine* world = chitin->m_pEngineWorld;
    if (!world || chitin->GetActiveEngine() != world)
        return false;
    CInfGame* game = chitin->m_pObjectGame;
    if (!game || game->m_visibleArea >= CINFGAME_MAX_AREAS)
        return false;
    CGameArea* area = game->m_gameAreas[game->m_visibleArea];
    if (!area || !area->m_bAreaLoaded)
        return false;

    CResRef mapRef = area->m_pResWED ? area->m_pResWED->GetResRef() : area->m_resRef;
    const CString refText = mapRef.GetResRefStr();
    std::string mapName(static_cast<const char*>(refText));
    if ((area->m_header.m_areaType & 0x40) != 0 && !mapName.empty() && mapName.back() == 'N')
        mapName.pop_back();
    if (mapName.empty())
        return false;
    return DecodeMapPng(mapName, area, png);
}

bool DecodeRequest(const platform::companion::AssetRequest& request, std::vector<unsigned char>* png, bool* hdUsed)
{
    if (hdUsed)
        *hdUsed = false;
    if (!png)
        return false;
    if (request.type == "map")
        return DecodeMapRequest(png);
    Image image;
    if (request.type == "mos") {
        MosaicImage mosaic;
        bool mosaicHd = false;
        if (!DecodeMosaicImage(request.name, &mosaic, &mosaicHd))
            return false;
        if (hdUsed)
            *hdUsed = mosaicHd;
        image = mosaic.image;
        if (request.hasCrop) {
            Image cropped;
            const int k = mosaic.scale;
            if (!CropImage(image, request.cropX * k, request.cropY * k, request.cropW * k, request.cropH * k, &cropped))
                return false;
            image = std::move(cropped);
        }
        ApplyMask(&image, request.mask);
    } else if (request.type == "bmp") {
        if (!DecodePortraitImage(request.name, &image, hdUsed))
            return false;
    } else {
        if (!DecodeBamImage(request, &image, hdUsed))
            return false;
    }
    return EncodeImage(image, png);
}

const bool g_assetDecoderRegistered = (platform::companion::SetAssetDecoder(&DecodeRequest), true);

} // namespace
