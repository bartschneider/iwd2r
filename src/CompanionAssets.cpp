// The engine's asset side for the optional companion server
// (platform/companion.h, issue #384 P3b). Nothing here is a recovered
// function and nothing is written to the game: a resource name is decoded
// from the player's own data with the engine's own CVidCell renderer, on the
// FX surface path CUIControlButtonSpellbookSpell::Render uses
// (CVidInf::FXPrep -> FXLock -> FXRender -> FXUnlock), and PNG-encoded into
// memory. platform::companion caches the bytes under its local cache folder
// and serves them from GET /api/asset?name=<resource>; no pack content is
// committed or shipped.
//
// Called on the main thread from platform::companion::Pump, never from the
// server thread; the decoder never runs in the replay mode.

#include "mfc.h"

#include "CChitin.h"
#include "CVidCell.h"
#include "CVidInf.h"
#include "CVidMode.h"
#include "platform/companion.h"
#include "platform/png.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace {

// Draw one frame of a BAM (sequence 0, frame 0) on the current video mode's
// FX surface and return it as ARGB pixels: the fill colour (the FX key) is
// transparent. This is the non-3d CVidInf path, with a private 32-bit buffer
// as a fallback if the FX surface is not available (headless tests or a
// video mode still being created).
bool RenderCellArgb(const std::string& name, std::vector<uint32_t>* argb, int* outWidth, int* outHeight)
{
    if (!argb || !outWidth || !outHeight || name.empty())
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

    argb->assign(pixels.size(), 0);
    for (size_t i = 0; i < pixels.size(); ++i) {
        const uint32_t pixel = pixels[i] & 0xFFFFFFu;
        if (pixel == key)
            continue; // transparent
        (*argb)[i] = 0xFF000000u | pixel;
    }
    *outWidth = width;
    *outHeight = height;
    return true;
}

bool DecodeAssetPng(const std::string& name, std::vector<unsigned char>* png)
{
    if (!png)
        return false;
    std::string normalized;
    if (!platform::companion::NormalizeAssetName(name, &normalized))
        return false;
    std::vector<uint32_t> argb;
    int width = 0;
    int height = 0;
    if (!RenderCellArgb(normalized, &argb, &width, &height))
        return false;
    png->clear();
    return platform::EncodePngRgba(argb.data(), width, height, width * 4, png) && !png->empty();
}

const bool g_assetDecoderRegistered = (platform::companion::SetAssetDecoder(&DecodeAssetPng), true);

} // namespace
