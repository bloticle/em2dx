namespace brush_test {
struct Mouse { LONG x,y,z; BYTE buttons[4]; };
static DWORD started;
static int mode;
static DWORD lastCheck;

void advance() {
    DWORD now=GetTickCount();
    if (!mode && now-lastCheck>=100) {
        lastCheck=now;
        if (DeleteFileW(L"em2dx_test_paint.flag")) mode=1;
        else if (DeleteFileW(L"em2dx_test_thinner.flag")) mode=2;
        else if (DeleteFileW(L"em2dx_test_pan.flag")) mode=3;
        started=now;
    }
    if (mode) {
        DWORD pid=0;
        GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        if (pid!=GetCurrentProcessId() || now-started>=3500 ||
            GetFileAttributesW(L"em2dx_brush_test.flag")==INVALID_FILE_ATTRIBUTES) mode=0;
    }
}

// Use only the focused game keyboard for a one-shot gameplay action.
static DWORD keyStart,keyCheck,keyScan;
DWORD testKey() {
    DWORD now=GetTickCount(),pid=0;
    if (!keyScan && now-keyCheck<50) return 0;
    keyCheck=now;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    if (pid!=GetCurrentProcessId() || GetFileAttributesW(L"em2dx_brush_test.flag")==INVALID_FILE_ATTRIBUTES)
        return keyScan=0;
    if (!keyScan) {
        if (DeleteFileW(L"em2dx_test_spin.flag")) keyScan=DIK_Q;
        else if (DeleteFileW(L"em2dx_test_jump.flag")) keyScan=DIK_SPACE;
        keyStart=now;
    }
    if (now-keyStart>130) keyScan=0;
    return keyScan;
}

template<class T> HRESULT report(T* device,DWORD bytes,void* buffer) {
    HRESULT hr=device->GetDeviceState(bytes,buffer);
    if (SUCCEEDED(hr) && buffer && bytes==256) {
        if (DWORD scan=testKey()) static_cast<BYTE*>(buffer)[scan]=0x80;
        return hr;
    }
    if (FAILED(hr) || !buffer || (bytes!=16 && bytes!=20)) return hr;
    advance();
    if (mode) {
        DWORD now=GetTickCount();
        auto* m=static_cast<Mouse*>(buffer);
        if (mode==3) m->x+=((now-started)/1750)%2?-12:12;
        else if (mode) m->buttons[mode-1]=0x80;
    }
    return hr;
}
// NiInputDI8Mouse consumes one event at a time until the queue empties.
// Deliver one make and one break, without replacing physical events.
template<class T> HRESULT events(T* device,DWORD stride,DIDEVICEOBJECTDATA* buffer,DWORD* count,DWORD flags,bool keyboard) {
    DWORD capacity=count?*count:0;
    HRESULT hr=device->GetDeviceData(stride,buffer,count,flags);
    if (FAILED(hr) || !buffer || !capacity || *count || flags || (stride!=16 && stride!=20)) return hr;
    if (keyboard) {
        static DWORD previous=0;
        DWORD key=testKey();
        if (key==previous) return hr;
        DWORD data[5]={previous?previous:key,previous?0u:128u,GetTickCount(),0,0};
        previous=previous?0:key;
        memcpy(buffer,data,stride);
        *count=1;
        return DI_OK;
    }
    static int held=0;
    static DWORD moved=0;
    advance();
    DWORD now=GetTickCount(),offset=0,value=0;
    int want=mode==3?0:mode;
    if (held!=want) {
        if (held) { offset=11+held; held=0; }
        else { offset=11+want; value=0x80; held=want; }
    } else if (mode==3 && now-moved>=16) {
        moved=now;
        value=((now-started)/1750)%2?DWORD(-12):12;
    } else return hr;
    DWORD data[5]={offset,value,now,0,0};
    memcpy(buffer,data,stride);
    *count=1;
    return hr;
}
// Keep the original DirectInput instances intact. Forward every method
// except the two mouse reads and the creation of the mouse device.
struct MouseDeviceA final : IDirectInputDevice8A {
    IDirectInputDevice8A* original;
    ULONG refs=1;
    bool keyboard; explicit MouseDeviceA(IDirectInputDevice8A* value,bool keys) : original(value),keyboard(keys) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG remaining=--refs;
        if (!remaining) { original->Release(); delete this; }
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID a,LPVOID *b) override { return original->QueryInterface(a,b); }
    HRESULT STDMETHODCALLTYPE GetCapabilities(LPDIDEVCAPS a) override { return original->GetCapabilities(a); }
    HRESULT STDMETHODCALLTYPE EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACKA a,LPVOID b,DWORD c) override { return original->EnumObjects(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetProperty(REFGUID a,LPDIPROPHEADER b) override { return original->GetProperty(a,b); }
    HRESULT STDMETHODCALLTYPE SetProperty(REFGUID a,LPCDIPROPHEADER b) override { return original->SetProperty(a,b); }
    HRESULT STDMETHODCALLTYPE Acquire() override { return original->Acquire(); }
    HRESULT STDMETHODCALLTYPE Unacquire() override { return original->Unacquire(); }
    HRESULT STDMETHODCALLTYPE GetDeviceState(DWORD a,LPVOID b) override { return report(original,a,b); }
    HRESULT STDMETHODCALLTYPE GetDeviceData(DWORD a,LPDIDEVICEOBJECTDATA b,LPDWORD c,DWORD d) override { return events(original,a,b,c,d,keyboard); }
    HRESULT STDMETHODCALLTYPE SetDataFormat(LPCDIDATAFORMAT a) override { return original->SetDataFormat(a); }
    HRESULT STDMETHODCALLTYPE SetEventNotification(HANDLE a) override { return original->SetEventNotification(a); }
    HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND a,DWORD b) override { return original->SetCooperativeLevel(a,b); }
    HRESULT STDMETHODCALLTYPE GetObjectInfo(LPDIDEVICEOBJECTINSTANCEA a,DWORD b,DWORD c) override { return original->GetObjectInfo(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetDeviceInfo(LPDIDEVICEINSTANCEA a) override { return original->GetDeviceInfo(a); }
    HRESULT STDMETHODCALLTYPE RunControlPanel(HWND a,DWORD b) override { return original->RunControlPanel(a,b); }
    HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE a,DWORD b,REFGUID c) override { return original->Initialize(a,b,c); }
    HRESULT STDMETHODCALLTYPE CreateEffect(REFGUID a,LPCDIEFFECT b,LPDIRECTINPUTEFFECT * c,LPUNKNOWN d) override { return original->CreateEffect(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE EnumEffects(LPDIENUMEFFECTSCALLBACKA a,LPVOID b,DWORD c) override { return original->EnumEffects(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetEffectInfo(LPDIEFFECTINFOA a,REFGUID b) override { return original->GetEffectInfo(a,b); }
    HRESULT STDMETHODCALLTYPE GetForceFeedbackState(LPDWORD a) override { return original->GetForceFeedbackState(a); }
    HRESULT STDMETHODCALLTYPE SendForceFeedbackCommand(DWORD a) override { return original->SendForceFeedbackCommand(a); }
    HRESULT STDMETHODCALLTYPE EnumCreatedEffectObjects(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK a,LPVOID b,DWORD c) override { return original->EnumCreatedEffectObjects(a,b,c); }
    HRESULT STDMETHODCALLTYPE Escape(LPDIEFFESCAPE a) override { return original->Escape(a); }
    HRESULT STDMETHODCALLTYPE Poll() override { return original->Poll(); }
    HRESULT STDMETHODCALLTYPE SendDeviceData(DWORD a,LPCDIDEVICEOBJECTDATA b,LPDWORD c,DWORD d) override { return original->SendDeviceData(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE EnumEffectsInFile(LPCSTR a,LPDIENUMEFFECTSINFILECALLBACK b,LPVOID c,DWORD d) override { return original->EnumEffectsInFile(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE WriteEffectToFile(LPCSTR a,DWORD b,LPDIFILEEFFECT c,DWORD d) override { return original->WriteEffectToFile(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE BuildActionMap(LPDIACTIONFORMATA a,LPCSTR b,DWORD c) override { return original->BuildActionMap(a,b,c); }
    HRESULT STDMETHODCALLTYPE SetActionMap(LPDIACTIONFORMATA a,LPCSTR b,DWORD c) override { return original->SetActionMap(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetImageInfo(LPDIDEVICEIMAGEINFOHEADERA a) override { return original->GetImageInfo(a); }
};
struct InputsA final : IDirectInput8A {
    IDirectInput8A* original;
    ULONG refs=1;
    explicit InputsA(IDirectInput8A* value) : original(value) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG remaining=--refs;
        if (!remaining) { original->Release(); delete this; }
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID a,LPVOID *b) override { return original->QueryInterface(a,b); }
    HRESULT STDMETHODCALLTYPE CreateDevice(REFGUID a,LPDIRECTINPUTDEVICE8A * b,LPUNKNOWN c) override { 
        HRESULT hr=original->CreateDevice(a,b,c);
        constexpr GUID mouse={0x6f1d2b60,0xd5a0,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0,0}};
        constexpr GUID keys={0x6f1d2b61,0xd5a0,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0,0}};
        if (SUCCEEDED(hr) && b && *b && (IsEqualGUID(a,mouse) || IsEqualGUID(a,keys)))
            *b=new MouseDeviceA(*b,IsEqualGUID(a,keys));
        return hr;
    }
    HRESULT STDMETHODCALLTYPE EnumDevices(DWORD a,LPDIENUMDEVICESCALLBACKA b,LPVOID c,DWORD d) override { return original->EnumDevices(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE GetDeviceStatus(REFGUID a) override { return original->GetDeviceStatus(a); }
    HRESULT STDMETHODCALLTYPE RunControlPanel(HWND a,DWORD b) override { return original->RunControlPanel(a,b); }
    HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE a,DWORD b) override { return original->Initialize(a,b); }
    HRESULT STDMETHODCALLTYPE FindDevice(REFGUID a,LPCSTR b,LPGUID c) override { return original->FindDevice(a,b,c); }
    HRESULT STDMETHODCALLTYPE EnumDevicesBySemantics(LPCSTR a,LPDIACTIONFORMATA b,LPDIENUMDEVICESBYSEMANTICSCBA c,LPVOID d,DWORD e) override { return original->EnumDevicesBySemantics(a,b,c,d,e); }
    HRESULT STDMETHODCALLTYPE ConfigureDevices(LPDICONFIGUREDEVICESCALLBACK a,LPDICONFIGUREDEVICESPARAMSA b,DWORD c,LPVOID d) override { return original->ConfigureDevices(a,b,c,d); }
};
struct MouseDeviceW final : IDirectInputDevice8W {
    IDirectInputDevice8W* original;
    ULONG refs=1;
    bool keyboard; explicit MouseDeviceW(IDirectInputDevice8W* value,bool keys) : original(value),keyboard(keys) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG remaining=--refs;
        if (!remaining) { original->Release(); delete this; }
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID a,LPVOID *b) override { return original->QueryInterface(a,b); }
    HRESULT STDMETHODCALLTYPE GetCapabilities(LPDIDEVCAPS a) override { return original->GetCapabilities(a); }
    HRESULT STDMETHODCALLTYPE EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACKW a,LPVOID b,DWORD c) override { return original->EnumObjects(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetProperty(REFGUID a,LPDIPROPHEADER b) override { return original->GetProperty(a,b); }
    HRESULT STDMETHODCALLTYPE SetProperty(REFGUID a,LPCDIPROPHEADER b) override { return original->SetProperty(a,b); }
    HRESULT STDMETHODCALLTYPE Acquire() override { return original->Acquire(); }
    HRESULT STDMETHODCALLTYPE Unacquire() override { return original->Unacquire(); }
    HRESULT STDMETHODCALLTYPE GetDeviceState(DWORD a,LPVOID b) override { return report(original,a,b); }
    HRESULT STDMETHODCALLTYPE GetDeviceData(DWORD a,LPDIDEVICEOBJECTDATA b,LPDWORD c,DWORD d) override { return events(original,a,b,c,d,keyboard); }
    HRESULT STDMETHODCALLTYPE SetDataFormat(LPCDIDATAFORMAT a) override { return original->SetDataFormat(a); }
    HRESULT STDMETHODCALLTYPE SetEventNotification(HANDLE a) override { return original->SetEventNotification(a); }
    HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND a,DWORD b) override { return original->SetCooperativeLevel(a,b); }
    HRESULT STDMETHODCALLTYPE GetObjectInfo(LPDIDEVICEOBJECTINSTANCEW a,DWORD b,DWORD c) override { return original->GetObjectInfo(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetDeviceInfo(LPDIDEVICEINSTANCEW a) override { return original->GetDeviceInfo(a); }
    HRESULT STDMETHODCALLTYPE RunControlPanel(HWND a,DWORD b) override { return original->RunControlPanel(a,b); }
    HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE a,DWORD b,REFGUID c) override { return original->Initialize(a,b,c); }
    HRESULT STDMETHODCALLTYPE CreateEffect(REFGUID a,LPCDIEFFECT b,LPDIRECTINPUTEFFECT * c,LPUNKNOWN d) override { return original->CreateEffect(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE EnumEffects(LPDIENUMEFFECTSCALLBACKW a,LPVOID b,DWORD c) override { return original->EnumEffects(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetEffectInfo(LPDIEFFECTINFOW a,REFGUID b) override { return original->GetEffectInfo(a,b); }
    HRESULT STDMETHODCALLTYPE GetForceFeedbackState(LPDWORD a) override { return original->GetForceFeedbackState(a); }
    HRESULT STDMETHODCALLTYPE SendForceFeedbackCommand(DWORD a) override { return original->SendForceFeedbackCommand(a); }
    HRESULT STDMETHODCALLTYPE EnumCreatedEffectObjects(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK a,LPVOID b,DWORD c) override { return original->EnumCreatedEffectObjects(a,b,c); }
    HRESULT STDMETHODCALLTYPE Escape(LPDIEFFESCAPE a) override { return original->Escape(a); }
    HRESULT STDMETHODCALLTYPE Poll() override { return original->Poll(); }
    HRESULT STDMETHODCALLTYPE SendDeviceData(DWORD a,LPCDIDEVICEOBJECTDATA b,LPDWORD c,DWORD d) override { return original->SendDeviceData(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE EnumEffectsInFile(LPCWSTR a,LPDIENUMEFFECTSINFILECALLBACK b,LPVOID c,DWORD d) override { return original->EnumEffectsInFile(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE WriteEffectToFile(LPCWSTR a,DWORD b,LPDIFILEEFFECT c,DWORD d) override { return original->WriteEffectToFile(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE BuildActionMap(LPDIACTIONFORMATW a,LPCWSTR b,DWORD c) override { return original->BuildActionMap(a,b,c); }
    HRESULT STDMETHODCALLTYPE SetActionMap(LPDIACTIONFORMATW a,LPCWSTR b,DWORD c) override { return original->SetActionMap(a,b,c); }
    HRESULT STDMETHODCALLTYPE GetImageInfo(LPDIDEVICEIMAGEINFOHEADERW a) override { return original->GetImageInfo(a); }
};
struct InputsW final : IDirectInput8W {
    IDirectInput8W* original;
    ULONG refs=1;
    explicit InputsW(IDirectInput8W* value) : original(value) {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG remaining=--refs;
        if (!remaining) { original->Release(); delete this; }
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID a,LPVOID *b) override { return original->QueryInterface(a,b); }
    HRESULT STDMETHODCALLTYPE CreateDevice(REFGUID a,LPDIRECTINPUTDEVICE8W * b,LPUNKNOWN c) override { 
        HRESULT hr=original->CreateDevice(a,b,c);
        constexpr GUID mouse={0x6f1d2b60,0xd5a0,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0,0}};
        constexpr GUID keys={0x6f1d2b61,0xd5a0,0x11cf,{0xbf,0xc7,0x44,0x45,0x53,0x54,0,0}};
        if (SUCCEEDED(hr) && b && *b && (IsEqualGUID(a,mouse) || IsEqualGUID(a,keys)))
            *b=new MouseDeviceW(*b,IsEqualGUID(a,keys));
        return hr;
    }
    HRESULT STDMETHODCALLTYPE EnumDevices(DWORD a,LPDIENUMDEVICESCALLBACKW b,LPVOID c,DWORD d) override { return original->EnumDevices(a,b,c,d); }
    HRESULT STDMETHODCALLTYPE GetDeviceStatus(REFGUID a) override { return original->GetDeviceStatus(a); }
    HRESULT STDMETHODCALLTYPE RunControlPanel(HWND a,DWORD b) override { return original->RunControlPanel(a,b); }
    HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE a,DWORD b) override { return original->Initialize(a,b); }
    HRESULT STDMETHODCALLTYPE FindDevice(REFGUID a,LPCWSTR b,LPGUID c) override { return original->FindDevice(a,b,c); }
    HRESULT STDMETHODCALLTYPE EnumDevicesBySemantics(LPCWSTR a,LPDIACTIONFORMATW b,LPDIENUMDEVICESBYSEMANTICSCBW c,LPVOID d,DWORD e) override { return original->EnumDevicesBySemantics(a,b,c,d,e); }
    HRESULT STDMETHODCALLTYPE ConfigureDevices(LPDICONFIGUREDEVICESCALLBACK a,LPDICONFIGUREDEVICESPARAMSW b,DWORD c,LPVOID d) override { return original->ConfigureDevices(a,b,c,d); }
};
void attach(REFIID id,void*& p) {
    if (id.Data1==0xbf798030) p=new InputsA(static_cast<IDirectInput8A*>(p));
    if (id.Data1==0xbf798031) p=new InputsW(static_cast<IDirectInput8W*>(p));
}
}
