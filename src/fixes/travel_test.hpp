#pragma once
// Only compiled into the isolated Steam travel fixture.
static bool __fastcall suppressSave(void*,void*,const char*,void*,int) {
    log_line("TRAVEL_TEST: isolated checkpoint");return true;
}
static bool isolateTravelSaves() {
    auto write=reinterpret_cast<Ptr>(delta+0xb2f717);
    if(memcmp(write,"\xff\xd2\x84\xc0\x75\x0b",6) ||
       memcmp(write-9,"\x8b\x10\x8b\x12\x53\x51\x55\x8b\xc8",9) ||
       memcmp(reinterpret_cast<void*>(delta+0xec7ba0),"\xd9\xee\x83\xec\x0c\x56",6))return false;
    DWORD old;
    if(!VirtualProtect(write-9,11,PAGE_EXECUTE_READWRITE,&old))return false;
    // The test call uses the existing three arguments and stack cleanup.
    write[-9]=0xba;
    auto fn=&suppressSave;
    memcpy(write-8,&fn,4);
    write[-4]=0x53;write[-3]=0x51;write[-2]=0x55;write[-1]=0x90;
    VirtualProtect(write-9,11,old,&old);
    FlushInstructionCache(GetCurrentProcess(),write-9,11);
    return true;
}
