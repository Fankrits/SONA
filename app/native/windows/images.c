// Pictures: PNG through the Windows Imaging Component, and the scaling and conversion that
// icons and thumbnails need.
#include "win.h"

#include <wincodec.h>

#define IMAGE_SIDE_MAX 16384u

// A WIC factory for this thread, or NULL. The caller has set up COM.
static IWICImagingFactory *factory(void) {
    IWICImagingFactory *out = NULL;
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                                (void **)&out))) {
        return NULL;
    }
    return out;
}

// The first picture of the data in memory, converted to straight BGRA.
static IWICBitmapSource *decode(IWICImagingFactory *wic, const uint8_t *data, size_t len) {
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *converter = NULL;
    IWICBitmapSource *out = NULL;
    if (len <= 0xffffffffu && SUCCEEDED(IWICImagingFactory_CreateStream(wic, &stream)) &&
        SUCCEEDED(IWICStream_InitializeFromMemory(stream, (BYTE *)data, (DWORD)len)) &&
        SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(wic, (IStream *)stream, NULL,
                                                             WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame)) &&
        SUCCEEDED(IWICImagingFactory_CreateFormatConverter(wic, &converter)) &&
        SUCCEEDED(IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame,
                                                 &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0,
                                                 WICBitmapPaletteTypeCustom))) {
        out = (IWICBitmapSource *)converter;
        converter = NULL;
    }
    // The converter holds the frame, the decoder and the stream while it is read from.
    if (converter) IWICFormatConverter_Release(converter);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (stream) IWICStream_Release(stream);
    return out;
}

static uint8_t *stream_bytes(IStream *stream, size_t *len) {
    STATSTG stat;
    HGLOBAL global = NULL;
    if (FAILED(IStream_Stat(stream, &stat, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream, &global))) {
        return NULL;
    }
    size_t size = (size_t)stat.cbSize.QuadPart;
    const uint8_t *bytes = GlobalLock(global);
    uint8_t *out = bytes && size ? malloc(size) : NULL;
    if (out) {
        memcpy(out, bytes, size);
        *len = size;
    }
    if (bytes) GlobalUnlock(global);
    return out;
}

static uint8_t *encode_png(IWICImagingFactory *wic, IWICBitmapSource *source, size_t *len) {
    IStream *stream = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    uint8_t *out = NULL;
    UINT w = 0, h = 0;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(IWICBitmapSource_GetSize(source, &w, &h)) && w && h &&
        SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &stream)) &&
        SUCCEEDED(IWICImagingFactory_CreateEncoder(wic, &GUID_ContainerFormatPng, NULL, &encoder)) &&
        SUCCEEDED(IWICBitmapEncoder_Initialize(encoder, stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Initialize(frame, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetSize(frame, w, h)) &&
        SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(frame, &format)) &&
        SUCCEEDED(IWICBitmapFrameEncode_WriteSource(frame, source, NULL)) &&
        SUCCEEDED(IWICBitmapFrameEncode_Commit(frame)) && SUCCEEDED(IWICBitmapEncoder_Commit(encoder))) {
        out = stream_bytes(stream, len);
    }
    if (frame) IWICBitmapFrameEncode_Release(frame);
    if (encoder) IWICBitmapEncoder_Release(encoder);
    if (stream) IStream_Release(stream);
    return out;
}

uint8_t *sona_png_of_dib(const uint8_t *dib, size_t len, size_t *out_len) {
    BITMAPINFOHEADER header;
    if (len < sizeof header) return NULL;
    memcpy(&header, dib, sizeof header);
    if (header.biSize < sizeof header || header.biSize > len) return NULL;
    // A bitmap file is a DIB behind a short header that says where the pixels start.
    size_t colors = header.biClrUsed;
    if (!colors && header.biBitCount <= 8) colors = (size_t)1 << header.biBitCount;
    size_t masks = 0;
    if (header.biSize == sizeof header && header.biCompression == BI_BITFIELDS) masks = 12;
    size_t offset = (size_t)header.biSize + masks + colors * 4;
    if (colors > 256 || offset > len || len > 0x7fffffff - sizeof(BITMAPFILEHEADER)) return NULL;
    size_t size = sizeof(BITMAPFILEHEADER) + len;
    uint8_t *file = malloc(size);
    if (!file) return NULL;
    BITMAPFILEHEADER start = { 0 };
    start.bfType = 0x4d42; // "BM"
    start.bfSize = (DWORD)size;
    start.bfOffBits = (DWORD)(sizeof start + offset);
    memcpy(file, &start, sizeof start);
    memcpy(file + sizeof start, dib, len);
    uint8_t *png = NULL;
    IWICImagingFactory *wic = factory();
    IWICBitmapSource *source = wic ? decode(wic, file, size) : NULL;
    if (source) {
        png = encode_png(wic, source, out_len);
        IWICBitmapSource_Release(source);
    }
    if (wic) IWICImagingFactory_Release(wic);
    free(file);
    return png;
}

uint8_t *sona_bgra_of_png(const uint8_t *png, size_t len, uint32_t *w, uint32_t *h) {
    IWICImagingFactory *wic = factory();
    IWICBitmapSource *source = wic ? decode(wic, png, len) : NULL;
    uint8_t *out = NULL;
    UINT width = 0, height = 0;
    if (source && SUCCEEDED(IWICBitmapSource_GetSize(source, &width, &height)) && width && height &&
        width <= IMAGE_SIDE_MAX && height <= IMAGE_SIDE_MAX && (uint64_t)width * height <= 64u * 1024 * 1024) {
        size_t size = (size_t)width * height * 4;
        out = malloc(size);
        if (out && FAILED(IWICBitmapSource_CopyPixels(source, NULL, width * 4, (UINT)size, out))) {
            free(out);
            out = NULL;
        }
        if (out) {
            *w = width;
            *h = height;
        }
    }
    if (source) IWICBitmapSource_Release(source);
    if (wic) IWICImagingFactory_Release(wic);
    return out;
}

void sona_scale_rgba(const uint8_t *src, uint32_t sw, uint32_t sh, uint8_t *dst, uint32_t dw, uint32_t dh) {
    for (uint32_t y = 0; y < dh; y++) {
        uint32_t y0 = (uint32_t)((uint64_t)y * sh / dh);
        uint32_t y1 = (uint32_t)((uint64_t)(y + 1) * sh / dh);
        if (y1 <= y0) y1 = y0 + 1;
        for (uint32_t x = 0; x < dw; x++) {
            uint32_t x0 = (uint32_t)((uint64_t)x * sw / dw);
            uint32_t x1 = (uint32_t)((uint64_t)(x + 1) * sw / dw);
            if (x1 <= x0) x1 = x0 + 1;
            // Colours weighted by their alpha, so clear pixels leave no dark fringe.
            uint64_t sum[3] = { 0 }, alpha = 0;
            for (uint32_t j = y0; j < y1; j++) {
                for (uint32_t i = x0; i < x1; i++) {
                    const uint8_t *p = src + ((size_t)j * sw + i) * 4;
                    for (int c = 0; c < 3; c++) sum[c] += (uint64_t)p[c] * p[3];
                    alpha += p[3];
                }
            }
            uint64_t count = (uint64_t)(x1 - x0) * (y1 - y0);
            uint8_t *to = dst + ((size_t)y * dw + x) * 4;
            for (int c = 0; c < 3; c++) to[c] = alpha ? (uint8_t)((sum[c] + alpha / 2) / alpha) : 0;
            to[3] = (uint8_t)((alpha + count / 2) / count);
        }
    }
}

HICON sona_icon_of_rgba(const uint8_t *rgba, uint32_t size) {
    BITMAPV5HEADER header = { 0 };
    header.bV5Size = sizeof header;
    header.bV5Width = (LONG)size;
    header.bV5Height = -(LONG)size; // top down
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00ff0000;
    header.bV5GreenMask = 0x0000ff00;
    header.bV5BlueMask = 0x000000ff;
    header.bV5AlphaMask = 0xff000000;
    void *pixels = NULL;
    HDC screen = GetDC(NULL);
    HBITMAP color = CreateDIBSection(screen, (const BITMAPINFO *)&header, DIB_RGB_COLORS, &pixels, NULL, 0);
    ReleaseDC(NULL, screen);
    HBITMAP mask = CreateBitmap((int)size, (int)size, 1, 1, NULL);
    HICON icon = NULL;
    if (color && mask && pixels) {
        uint8_t *to = pixels;
        for (size_t i = 0; i < (size_t)size * size * 4; i += 4) {
            to[i] = rgba[i + 2];
            to[i + 1] = rgba[i + 1];
            to[i + 2] = rgba[i];
            to[i + 3] = rgba[i + 3];
        }
        ICONINFO info = { 0 };
        info.fIcon = TRUE;
        info.hbmColor = color;
        info.hbmMask = mask;
        icon = CreateIconIndirect(&info);
    }
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

bool sona_rgba_of_bitmap(HBITMAP bitmap, uint8_t *out, uint32_t size) {
    BITMAP info;
    // Smaller than any icon is a placeholder, such as the blank one Wine's shell returns.
    if (!GetObjectW(bitmap, sizeof info, &info) || info.bmWidth < 8 || info.bmHeight < 8 ||
        info.bmWidth > 1024 || info.bmHeight > 1024 || !size) {
        return false;
    }
    uint32_t w = (uint32_t)info.bmWidth, h = (uint32_t)info.bmHeight;
    BITMAPINFO want = { 0 };
    want.bmiHeader.biSize = sizeof want.bmiHeader;
    want.bmiHeader.biWidth = (LONG)w;
    want.bmiHeader.biHeight = -(LONG)h; // top down
    want.bmiHeader.biPlanes = 1;
    want.bmiHeader.biBitCount = 32;
    want.bmiHeader.biCompression = BI_RGB;
    uint8_t *pixels = malloc((size_t)w * h * 4);
    HDC screen = GetDC(NULL);
    bool ok = pixels && GetDIBits(screen, bitmap, 0, h, pixels, &want, DIB_RGB_COLORS) == (int)h;
    ReleaseDC(NULL, screen);
    if (ok) {
        bool alpha = false;
        for (size_t i = 3; i < (size_t)w * h * 4 && !alpha; i += 4) alpha = pixels[i] != 0;
        // Premultiplied BGRA (or opaque, without alpha) to straight RGBA.
        for (size_t i = 0; i < (size_t)w * h * 4; i += 4) {
            uint8_t b = pixels[i], g = pixels[i + 1], r = pixels[i + 2], a = alpha ? pixels[i + 3] : 255;
            unsigned half = a / 2u;
            pixels[i] = a ? (uint8_t)((r * 255u + half) / a > 255 ? 255 : (r * 255u + half) / a) : 0;
            pixels[i + 1] = a ? (uint8_t)((g * 255u + half) / a > 255 ? 255 : (g * 255u + half) / a) : 0;
            pixels[i + 2] = a ? (uint8_t)((b * 255u + half) / a > 255 ? 255 : (b * 255u + half) / a) : 0;
            pixels[i + 3] = a;
        }
        // Scaled to fit and centred.
        uint32_t fw = w >= h ? size : (uint32_t)((uint64_t)w * size / h);
        uint32_t fh = h >= w ? size : (uint32_t)((uint64_t)h * size / w);
        fw = fw ? fw : 1;
        fh = fh ? fh : 1;
        uint8_t *fit = malloc((size_t)fw * fh * 4);
        ok = fit != NULL;
        if (ok) {
            sona_scale_rgba(pixels, w, h, fit, fw, fh);
            memset(out, 0, (size_t)size * size * 4);
            uint32_t left = (size - fw) / 2, top = (size - fh) / 2;
            for (uint32_t y = 0; y < fh; y++) {
                memcpy(out + ((size_t)(top + y) * size + left) * 4, fit + (size_t)y * fw * 4, (size_t)fw * 4);
            }
        }
        free(fit);
    }
    free(pixels);
    return ok;
}
