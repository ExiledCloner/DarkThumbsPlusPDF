#include "StdAfx.h"
#include "pdfium_renderer.h"
#include <vector>
#include <algorithm>
#include <limits>

namespace
{
    // PDFium 108 C API declarations. Resolve at runtime so the shell extension
    // can still load if pdfium.dll is absent or has the wrong architecture.
    typedef void* FPDF_DOCUMENT;
    typedef void* FPDF_PAGE;
    typedef void* FPDF_BITMAP;
    typedef void (__stdcall *PFN_FPDF_InitLibrary)(void);
    typedef FPDF_DOCUMENT (__stdcall *PFN_FPDF_LoadMemDocument)(const void*, int, const char*);
    typedef int (__stdcall *PFN_FPDF_GetPageCount)(FPDF_DOCUMENT);
    typedef FPDF_PAGE (__stdcall *PFN_FPDF_LoadPage)(FPDF_DOCUMENT, int);
    typedef double (__stdcall *PFN_FPDF_GetPageWidth)(FPDF_PAGE);
    typedef double (__stdcall *PFN_FPDF_GetPageHeight)(FPDF_PAGE);
    typedef FPDF_BITMAP (__stdcall *PFN_FPDFBitmap_CreateEx)(int, int, int, void*, int);
    typedef void (__stdcall *PFN_FPDFBitmap_FillRect)(FPDF_BITMAP, int, int, int, int, unsigned int);
    typedef void* (__stdcall *PFN_FPDFBitmap_GetBuffer)(FPDF_BITMAP);
    typedef int (__stdcall *PFN_FPDFBitmap_GetStride)(FPDF_BITMAP);
    typedef void (__stdcall *PFN_FPDF_RenderPageBitmap)(FPDF_BITMAP, FPDF_PAGE, int, int, int, int, int, int);
    typedef void (__stdcall *PFN_FPDFBitmap_Destroy)(FPDF_BITMAP);
    typedef void (__stdcall *PFN_FPDF_ClosePage)(FPDF_PAGE);
    typedef void (__stdcall *PFN_FPDF_CloseDocument)(FPDF_DOCUMENT);

    struct PdfiumApi
    {
        HMODULE module;
        PFN_FPDF_InitLibrary init;
        PFN_FPDF_LoadMemDocument loadMem;
        PFN_FPDF_GetPageCount pageCount;
        PFN_FPDF_LoadPage loadPage;
        PFN_FPDF_GetPageWidth pageWidth;
        PFN_FPDF_GetPageHeight pageHeight;
        PFN_FPDFBitmap_CreateEx bitmapCreate;
        PFN_FPDFBitmap_FillRect bitmapFill;
        PFN_FPDFBitmap_GetBuffer bitmapBuffer;
        PFN_FPDFBitmap_GetStride bitmapStride;
        PFN_FPDF_RenderPageBitmap renderPage;
        PFN_FPDFBitmap_Destroy bitmapDestroy;
        PFN_FPDF_ClosePage closePage;
        PFN_FPDF_CloseDocument closeDocument;
        PdfiumApi() : module(NULL), init(NULL), loadMem(NULL), pageCount(NULL),
            loadPage(NULL), pageWidth(NULL), pageHeight(NULL), bitmapCreate(NULL),
            bitmapFill(NULL), bitmapBuffer(NULL), bitmapStride(NULL), renderPage(NULL),
            bitmapDestroy(NULL), closePage(NULL), closeDocument(NULL) {}
    };

    PdfiumApi g_pdfium;
    volatile LONG g_pdfiumLoadState = 0; // 0 = not started, 1 = loading, 2 = load attempt completed

    template<typename T>
    bool Resolve(HMODULE module, const char* name, T& target)
    {
        target = reinterpret_cast<T>(GetProcAddress(module, name));
        return target != NULL;
    }

    void LoadPdfium()
    {
        HMODULE thisModule = NULL;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&LoadPdfiumOnce), &thisModule))
            return;

        WCHAR modulePath[MAX_PATH] = { 0 };
        DWORD length = GetModuleFileNameW(thisModule, modulePath, MAX_PATH);
        if (!length || length >= MAX_PATH)
            return;

        WCHAR* slash = wcsrchr(modulePath, L'\\');
        if (!slash) return;
        slash[1] = L'\0';
        wcscat_s(modulePath, MAX_PATH, L"pdfium.dll");

        // LOAD_WITH_ALTERED_SEARCH_PATH also allows PDFium's adjacent runtime
        // dependencies to be found on Windows 7 without newer loader flags.
        HMODULE dll = LoadLibraryExW(modulePath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!dll) return;

        bool ok =
            Resolve(dll, "FPDF_InitLibrary", g_pdfium.init) &&
            Resolve(dll, "FPDF_LoadMemDocument", g_pdfium.loadMem) &&
            Resolve(dll, "FPDF_GetPageCount", g_pdfium.pageCount) &&
            Resolve(dll, "FPDF_LoadPage", g_pdfium.loadPage) &&
            Resolve(dll, "FPDF_GetPageWidth", g_pdfium.pageWidth) &&
            Resolve(dll, "FPDF_GetPageHeight", g_pdfium.pageHeight) &&
            Resolve(dll, "FPDFBitmap_CreateEx", g_pdfium.bitmapCreate) &&
            Resolve(dll, "FPDFBitmap_FillRect", g_pdfium.bitmapFill) &&
            Resolve(dll, "FPDFBitmap_GetBuffer", g_pdfium.bitmapBuffer) &&
            Resolve(dll, "FPDFBitmap_GetStride", g_pdfium.bitmapStride) &&
            Resolve(dll, "FPDF_RenderPageBitmap", g_pdfium.renderPage) &&
            Resolve(dll, "FPDFBitmap_Destroy", g_pdfium.bitmapDestroy) &&
            Resolve(dll, "FPDF_ClosePage", g_pdfium.closePage) &&
            Resolve(dll, "FPDF_CloseDocument", g_pdfium.closeDocument);

        if (!ok)
        {
            FreeLibrary(dll);
            return;
        }

        g_pdfium.module = dll;
        g_pdfium.init();
        return;
    }
}

HRESULT ExtractPdfThumbnail(CString filepath, HBITMAP* phBmpThumbnail, SIZE thumbSize)
{
    if (!phBmpThumbnail) return E_POINTER;
    *phBmpThumbnail = NULL;

    LONG loadState = InterlockedCompareExchange(&g_pdfiumLoadState, 1, 0);
    if (loadState == 0)
    {
        LoadPdfium();
        InterlockedExchange(&g_pdfiumLoadState, 2);
    }
    else
    {
        while (InterlockedCompareExchange(&g_pdfiumLoadState, 2, 2) != 2)
            Sleep(0);
    }

    if (!g_pdfium.module)
        return E_FAIL;

    HANDLE file = CreateFileW(filepath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE |
        FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());

    LARGE_INTEGER fileSize;
    if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart <= 0 ||
        fileSize.QuadPart > (512LL * 1024 * 1024) ||
        fileSize.QuadPart > (std::numeric_limits<int>::max)())
    {
        CloseHandle(file);
        return E_FAIL;
    }

    std::vector<BYTE> bytes;
    try { bytes.resize(static_cast<size_t>(fileSize.QuadPart)); }
    catch (...) { CloseHandle(file); return E_OUTOFMEMORY; }

    DWORD readTotal = 0;
    while (readTotal < bytes.size())
    {
        size_t remaining = bytes.size() - static_cast<size_t>(readTotal);
        const size_t maxChunk = static_cast<size_t>(1024 * 1024);
        DWORD chunk = static_cast<DWORD>(remaining < maxChunk ? remaining : maxChunk);
        DWORD readNow = 0;
        if (!ReadFile(file, &bytes[readTotal], chunk, &readNow, NULL) || readNow == 0)
        {
            CloseHandle(file);
            return E_FAIL;
        }
        readTotal += readNow;
    }
    CloseHandle(file);

    FPDF_DOCUMENT document = g_pdfium.loadMem(&bytes[0], static_cast<int>(bytes.size()), NULL);
    if (!document) return E_FAIL;

    HRESULT result = E_FAIL;
    FPDF_PAGE page = NULL;
    FPDF_BITMAP bitmap = NULL;
    HBITMAP output = NULL;
    std::vector<BYTE> pixels;

    do
    {
        if (g_pdfium.pageCount(document) <= 0) break;
        page = g_pdfium.loadPage(document, 0);
        if (!page) break;

        double pageWidth = g_pdfium.pageWidth(page);
        double pageHeight = g_pdfium.pageHeight(page);
        if (pageWidth <= 0 || pageHeight <= 0) break;

        int targetW = thumbSize.cx > 0 ? thumbSize.cx : 256;
        int targetH = thumbSize.cy > 0 ? thumbSize.cy : 256;
        targetW = (std::max)(32, (std::min)(targetW, 2048));
        targetH = (std::max)(32, (std::min)(targetH, 2048));

        int drawW = targetW;
        int drawH = targetH;
        double scale = (std::min)(targetW / pageWidth, targetH / pageHeight);
        drawW = (std::max)(1, static_cast<int>(pageWidth * scale + 0.5));
        drawH = (std::max)(1, static_cast<int>(pageHeight * scale + 0.5));
        int offsetX = (targetW - drawW) / 2;
        int offsetY = (targetH - drawH) / 2;
        int stride = targetW * 4;

        pixels.resize(static_cast<size_t>(stride) * targetH);
        ZeroMemory(&pixels[0], pixels.size());

        // FPDFBitmap_BGRA = 4 in PDFium's public API.
        bitmap = g_pdfium.bitmapCreate(targetW, targetH, 4, &pixels[0], stride);
        if (!bitmap) break;

        g_pdfium.bitmapFill(bitmap, 0, 0, targetW, targetH, 0xFFFFFFFF);
        // FPDF_ANNOT = 0x01: include page annotations in the thumbnail.
        g_pdfium.renderPage(bitmap, page, offsetX, offsetY, drawW, drawH, 0, 0x01);

        BITMAPINFO info;
        ZeroMemory(&info, sizeof(info));
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = targetW;
        info.bmiHeader.biHeight = -targetH; // top-down DIB
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;

        void* dibBits = NULL;
        HDC dc = GetDC(NULL);
        output = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &dibBits, NULL, 0);
        ReleaseDC(NULL, dc);
        if (!output || !dibBits) break;

        CopyMemory(dibBits, &pixels[0], pixels.size());
        *phBmpThumbnail = output;
        output = NULL;
        result = S_OK;
    } while (false);

    if (output) DeleteObject(output);
    if (bitmap) g_pdfium.bitmapDestroy(bitmap);
    if (page) g_pdfium.closePage(page);
    g_pdfium.closeDocument(document);
    return result;
}
