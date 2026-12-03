#include "output/device_directory.hpp"

#include <windows.h>
// clang-format off
#include <initguid.h>  // definisce PKEY_Device_FriendlyName in questo file
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
// clang-format on

#include <atomic>

#include "util/log.hpp"

namespace karaoke::output {

using Microsoft::WRL::ComPtr;

namespace {

// Riceve le notifiche sui thread di Windows: alza solo un flag, il resto lo fa il thread
// dell'interfaccia con takeChanged().
class Watcher final : public IMMNotificationClient {
public:
    std::atomic<bool> changed{true};

    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs_; }  // vita gestita da Impl
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IMMNotificationClient)) {
            *out = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return mark(); }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return mark(); }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return mark(); }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole)
            mark();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    HRESULT mark() {
        changed = true;
        return S_OK;
    }
    std::atomic<ULONG> refs_{1};
};

}  // namespace

struct DeviceDirectory::Impl {
    ComPtr<IMMDeviceEnumerator> enumerator;
    Watcher watcher;
    bool registered = false;
};

DeviceDirectory::DeviceDirectory() : impl_(std::make_unique<Impl>()) {
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&impl_->enumerator));
    if (FAILED(hr)) {
        util::log("Elenco uscite non disponibile: COM non inizializzato?");
        return;
    }
    impl_->registered =
        SUCCEEDED(impl_->enumerator->RegisterEndpointNotificationCallback(&impl_->watcher));
}

DeviceDirectory::~DeviceDirectory() {
    if (impl_->registered)
        impl_->enumerator->UnregisterEndpointNotificationCallback(&impl_->watcher);
}

std::vector<OutputDevice> DeviceDirectory::list() const {
    std::vector<OutputDevice> out;
    if (!impl_->enumerator)
        return out;
    ComPtr<IMMDeviceCollection> devices;
    if (FAILED(impl_->enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)))
        return out;
    UINT count = 0;
    devices->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(devices->Item(i, &device)))
            continue;
        OutputDevice d;
        LPWSTR id = nullptr;
        if (FAILED(device->GetId(&id)))
            continue;
        d.id = id;
        CoTaskMemFree(id);
        ComPtr<IPropertyStore> props;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
            PROPVARIANT name;
            PropVariantInit(&name);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &name)) && name.vt == VT_LPWSTR)
                d.name = util::toUtf8(name.pwszVal);
            PropVariantClear(&name);
        }
        if (d.name.empty())
            d.name = util::toUtf8(d.id);
        out.push_back(std::move(d));
    }
    return out;
}

std::wstring DeviceDirectory::defaultId() const {
    if (!impl_->enumerator)
        return {};
    ComPtr<IMMDevice> device;
    if (FAILED(impl_->enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)))
        return {};
    LPWSTR id = nullptr;
    if (FAILED(device->GetId(&id)))
        return {};
    std::wstring out = id;
    CoTaskMemFree(id);
    return out;
}

bool DeviceDirectory::takeChanged() {
    return impl_->watcher.changed.exchange(false);
}

}  // namespace karaoke::output
