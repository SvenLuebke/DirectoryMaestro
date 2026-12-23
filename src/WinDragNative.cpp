// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "WinDragNative.h"

#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shldisp.h>

#include <cstring>

namespace {

// ---------------------------------------------------------------- the data object

struct Entry {
    FORMATETC fmt{};
    STGMEDIUM medium{};
};

static HGLOBAL copyGlobal(HGLOBAL src)
{
    const SIZE_T n = GlobalSize(src);
    HGLOBAL dst = GlobalAlloc(GMEM_MOVEABLE, n);
    if (!dst) return nullptr;
    void* s = GlobalLock(src);
    void* d = GlobalLock(dst);
    if (s && d) std::memcpy(d, s, n);
    if (d) GlobalUnlock(dst);
    if (s) GlobalUnlock(src);
    return dst;
}

class DataObject final : public IDataObject, public IDataObjectAsyncCapability
{
public:
    DataObject() = default;
    ~DataObject()
    {
        for (Entry& e : m_entries) ReleaseStgMedium(&e.medium);
    }

    void addGlobal(CLIPFORMAT cf, HGLOBAL h)
    {
        Entry e;
        e.fmt.cfFormat = cf;
        e.fmt.dwAspect = DVASPECT_CONTENT;
        e.fmt.lindex = -1;
        e.fmt.tymed = TYMED_HGLOBAL;
        e.medium.tymed = TYMED_HGLOBAL;
        e.medium.hGlobal = h;
        m_entries.push_back(e);
    }
    bool inOperation() const { return m_inOperation; }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
    {
        if (!out) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) *out = static_cast<IDataObject*>(this);
        else if (riid == IID_IDataObjectAsyncCapability) *out = static_cast<IDataObjectAsyncCapability*>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&m_refs)); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG n = InterlockedDecrement(&m_refs);
        if (n == 0) delete this;
        return ULONG(n);
    }

    // IDataObject
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* f, STGMEDIUM* m) override
    {
        if (!f || !m) return E_INVALIDARG;
        const Entry* e = find(f);
        if (!e) return DV_E_FORMATETC;
        m->tymed = TYMED_HGLOBAL;
        m->pUnkForRelease = nullptr;
        m->hGlobal = copyGlobal(e->medium.hGlobal);   // the caller frees its copy; ours stays for later reads
        return m->hGlobal ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* f) override { return f && find(f) ? S_OK : DV_E_FORMATETC; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* out) override
    {
        if (out) out->ptd = nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC* f, STGMEDIUM* m, BOOL release) override
    {
        // the shell and drop targets keep things here: drag image, drop description, performed effect, ...
        if (!f || !m || f->tymed != TYMED_HGLOBAL || m->tymed != TYMED_HGLOBAL) return E_NOTIMPL;
        HGLOBAL h = release ? m->hGlobal : copyGlobal(m->hGlobal);
        if (!h) return E_OUTOFMEMORY;
        if (release && m->pUnkForRelease) {   // we keep the memory, but must not hold the owner
            h = copyGlobal(m->hGlobal);
            ReleaseStgMedium(m);
            if (!h) return E_OUTOFMEMORY;
        }
        for (Entry& e : m_entries) {
            if (e.fmt.cfFormat == f->cfFormat && e.fmt.dwAspect == f->dwAspect && e.fmt.lindex == f->lindex) {
                ReleaseStgMedium(&e.medium);
                e.medium.tymed = TYMED_HGLOBAL;
                e.medium.hGlobal = h;
                e.medium.pUnkForRelease = nullptr;
                return S_OK;
            }
        }
        Entry e;
        e.fmt = *f;
        e.fmt.ptd = nullptr;
        e.medium.tymed = TYMED_HGLOBAL;
        e.medium.hGlobal = h;
        m_entries.push_back(e);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dir, IEnumFORMATETC** out) override
    {
        if (!out) return E_POINTER;
        if (dir != DATADIR_GET) { *out = nullptr; return E_NOTIMPL; }
        std::vector<FORMATETC> list;
        for (const Entry& e : m_entries) list.push_back(e.fmt);
        return SHCreateStdEnumFmtEtc(UINT(list.size()), list.data(), out);
    }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

    // IDataObjectAsyncCapability: the data stays valid, so a target may read it after the drop
    HRESULT STDMETHODCALLTYPE SetAsyncMode(BOOL async) override { m_async = async; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetAsyncMode(BOOL* async) override
    {
        if (!async) return E_INVALIDARG;
        *async = m_async;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE StartOperation(IBindCtx*) override { m_inOperation = TRUE; return S_OK; }
    HRESULT STDMETHODCALLTYPE InOperation(BOOL* in) override
    {
        if (!in) return E_INVALIDARG;
        *in = m_inOperation;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EndOperation(HRESULT, IBindCtx*, DWORD) override { m_inOperation = FALSE; return S_OK; }

private:
    const Entry* find(const FORMATETC* f) const
    {
        for (const Entry& e : m_entries)
            if (e.fmt.cfFormat == f->cfFormat && (f->tymed & TYMED_HGLOBAL) && (e.fmt.dwAspect == f->dwAspect)
                && (f->lindex == -1 || f->lindex == e.fmt.lindex))
                return &e;
        return nullptr;
    }

    LONG m_refs = 1;
    std::vector<Entry> m_entries;
    BOOL m_async = TRUE;
    BOOL m_inOperation = FALSE;
};

// ---------------------------------------------------------------- the drop source

// The drag goes on while the button that started it is held, and drops when it is let go; Esc or the other
// button cancels. A drag with the right button lets the target ask what to do (Explorer shows its menu).
class DropSource final : public IDropSource
{
public:
    explicit DropSource(bool right) : m_right(right) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override
    {
        if (!out) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropSource) { *out = static_cast<IDropSource*>(this); AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&m_refs)); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG n = InterlockedDecrement(&m_refs);
        if (n == 0) delete this;
        return ULONG(n);
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD keys) override
    {
        const DWORD own = m_right ? MK_RBUTTON : MK_LBUTTON, other = m_right ? MK_LBUTTON : MK_RBUTTON;
        if (escape || (keys & other)) return DRAGDROP_S_CANCEL;   // Esc, or the other button: stop
        // grfKeyState can lag behind (Qt reads the buttons itself for the same reason); with swapped buttons
        // the logical left one is the physical right one
        const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
        const int vk = m_right == swapped ? VK_LBUTTON : VK_RBUTTON;
        const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (!(keys & own) || !down) return DRAGDROP_S_DROP;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

private:
    LONG m_refs = 1;
    bool m_right;
};

static HGLOBAL makeDropFiles(const std::vector<std::wstring>& paths)
{
    size_t chars = 1;   // the final extra null
    for (const std::wstring& p : paths) chars += p.size() + 1;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + chars * sizeof(wchar_t));
    if (!h) return nullptr;
    auto* df = static_cast<DROPFILES*>(GlobalLock(h));
    if (!df) { GlobalFree(h); return nullptr; }
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    auto* out = reinterpret_cast<wchar_t*>(reinterpret_cast<char*>(df) + sizeof(DROPFILES));
    for (const std::wstring& p : paths) {
        for (wchar_t c : p) *out++ = (c == L'/') ? L'\\' : c;
        *out++ = L'\0';
    }
    *out = L'\0';
    GlobalUnlock(h);
    return h;
}

static HBITMAP makeBitmap(const WinDragImage& img)
{
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = img.width;
    bi.bmiHeader.biHeight = -img.height;   // top row first
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) std::memcpy(bits, img.bgraPremultiplied, size_t(img.width) * size_t(img.height) * 4);
    return bmp;
}

}   // namespace

WinDragResult winDragFiles(const std::vector<std::wstring>& paths, unsigned allowedEffects, const WinDragImage* image,
                           bool rightButton)
{
    WinDragResult r;
    if (paths.empty()) return r;
    HGLOBAL drop = makeDropFiles(paths);
    if (!drop) return r;
    auto* data = new DataObject;
    data->addGlobal(CF_HDROP, drop);
    auto* source = new DropSource(rightButton);

    // the picture under the pointer, drawn by the shell (and by every target that uses its helper)
    if (image && image->bgraPremultiplied && image->width > 0 && image->height > 0) {
        IDragSourceHelper* helper = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_IDragSourceHelper,
                                       reinterpret_cast<void**>(&helper))) && helper) {
            SHDRAGIMAGE sdi{};
            sdi.sizeDragImage.cx = image->width;
            sdi.sizeDragImage.cy = image->height;
            sdi.ptOffset.x = image->hotX;
            sdi.ptOffset.y = image->hotY;
            sdi.hbmpDragImage = makeBitmap(*image);
            sdi.crColorKey = CLR_NONE;
            if (sdi.hbmpDragImage && FAILED(helper->InitializeFromBitmap(&sdi, data)))
                DeleteObject(sdi.hbmpDragImage);   // on success the helper owns it
            helper->Release();
        }
    }

    DWORD effect = DROPEFFECT_NONE;
    const HRESULT hr = DoDragDrop(data, source, allowedEffects, &effect);
    r.dropped = hr == DRAGDROP_S_DROP;
    r.effect = r.dropped ? effect : 0;

    // Windows sends no button release to our own window when the drop lands there (QTBUG-66447):
    // post one, as Qt does after its own drags, so the view does not think the button is still down.
    POINT pt{};
    GetCursorPos(&pt);
    if (HWND w = WindowFromPoint(pt)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId()) {
            r.onOwnWindow = true;
            POINT c = pt;
            ScreenToClient(w, &c);
            PostMessageW(w, rightButton ? WM_RBUTTONUP : WM_LBUTTONUP, 0, MAKELPARAM(c.x, c.y));
        }
    }
    source->Release();
    data->Release();   // a target reading later (asynchronously) still holds its own reference
    return r;
}
