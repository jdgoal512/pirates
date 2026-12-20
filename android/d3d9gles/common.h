// What every file of libd3d9metal shares: Wine's Direct3D 9 headers (the vtable ABI the game and the engine were built
// against), the log and the counted "not implemented" report. Plan: docs/features/macos_port.md (Metal backend).
// This part of the library is plain C++ with no Apple headers: Objective-C's BOOL and Wine's collide, so Metal is only
// touched in the .mm files, through gl_backend.h.
#pragma once

#include <windows.h>
#include <d3d9.h>

#include <atomic>
#include <cstdint>
#include <cstring>

#include "log.h"

namespace d3d9gles {

// Samples per pixel of a D3DMULTISAMPLE_TYPE: 1 for NONE, 2..8 for the counted types, 0 for the others (NONMASKABLE, 9 and up).
inline unsigned SampleCountOf(D3DMULTISAMPLE_TYPE type) {
    return type == D3DMULTISAMPLE_NONE ? 1u : (unsigned)type >= 2 && (unsigned)type <= 8 ? (unsigned)type : 0u;
}

// The base of every COM object here: an atomic reference count and nothing else.
template <class Interface>
class Refcounted : public Interface {
public:
    virtual ~Refcounted() {}
    STDMETHOD(QueryInterface)(REFIID riid, void** object) override {
        if (object == NULL) {
            return E_POINTER;
        }
        if (IsEqualGUID(riid, IID_IUnknown) || Matches(riid)) {
            *object = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *object = NULL;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return ++m_refs; }
    STDMETHOD_(ULONG, Release)() override {
        ULONG left = --m_refs;
        if (left == 0) {
            delete this;
        }
        return left;
    }

protected:
    virtual bool Matches(REFIID riid) const = 0;
    std::atomic<ULONG> m_refs{1};
};

}  // namespace d3d9gles
