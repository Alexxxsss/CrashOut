#pragma once
#include <objbase.h>
#include <stdexcept>

namespace CrashOut
{
    // Keep WIC and Windows file dialogs initialized for the lifetime of the app.
    class ComApartment
    {
    public:
        ComApartment()
        {
            const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            if (FAILED(result) && result != RPC_E_CHANGED_MODE)
                throw std::runtime_error("Cannot initialize COM.");
            myOwnsCom = SUCCEEDED(result);
        }
        ~ComApartment() { if (myOwnsCom) CoUninitialize(); }
        ComApartment(const ComApartment&) = delete;
        ComApartment& operator=(const ComApartment&) = delete;
    private:
        bool myOwnsCom = false;
    };
}
