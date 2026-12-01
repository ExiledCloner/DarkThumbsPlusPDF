#pragma once
#include <windows.h>
#include <atlstr.h>

HRESULT ExtractPdfThumbnail(CString filepath, HBITMAP* phBmpThumbnail, SIZE thumbSize);
