"""Exercise the actual Options AVM1 handlers against the native settings session.

This is a small instruction runner for the two pinned PC movies. It models
the interfaces to widgets and ItemMatrix. It cannot check fonts, hit testing,
controller focus, transitions or the Scaleform VM's own implementation.
"""
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def pushed(data, pool, registers):
    while data:
        kind, data = data[0], data[1:]
        if kind == 0:
            text, data = data.split(b'\0', 1)
            yield text.decode()
        elif kind in (2, 3):
            yield None
        elif kind in (4, 5, 8):
            index, data = data[0], data[1:]
            yield (registers[index] if kind == 4 else bool(index) if kind == 5 else pool[index])
        elif kind == 7:
            yield int.from_bytes(data[:4], "little", signed=True)
            data = data[4:]
        elif kind == 6:
            yield int(struct.unpack("<d", data[4:8]+data[:4])[0])
            data = data[8:]
        else:
            raise AssertionError(kind)


class Movie:
    def __init__(self, data, actions, session, online=False):
        self.session = session
        self.receive()
        self.pool = data[5:3+int.from_bytes(data[1:3], "little")].decode().split('\0')
        self.methods = {}
        for at, op, header, begin in actions(data, 0, len(data)):
            if op != 0x8e:
                continue
            end = begin + int.from_bytes(header[-2:], "little")
            code = {i: (kind, arg, pos) for i, kind, arg, pos in actions(data, begin, end)}
            self.methods[self.pool[data[at-1]]] = (begin, end, code)
        self.view = {k: {"_name": k} for k in self.pool
                     if k.startswith(("b_", "slider_", "t_"))}
        self.view.update(GENERAL_OPTIONS=1, TV_SETTINGS=2, THREE_D_SETTINGS=3, PLAYER_CONTROLS=4,
                         _displayState=1, _spacer={}, edge={}, playerControls={},
                         tvsettings={"slider_brightness": {}}, threeDsettings={"b_3DEnabled": {}, "slider_3DStrength": {}})
        self.level = {"dxmp": online}
        self.key = 0
        self.globals = {"Key": {}, "_level0": self.level, "mx": {"utils": {"Delegate": {}}},
                        "em2": {"Constants": {name: i for i, name in enumerate(self.pool) if name.startswith("OPTION_")},
                                "Input": {}, "shared": {}, "Events": {}, "SFX": {}}}
        self.commands = []
        self.retail_saves = 0
        self.run("init")
        self.run("_setText")
        self.run("_showGeneralOptions")

    def receive(self):
        self.payload = {"music": 44, "sfx": 81, "invertY": False, "subtitles": True,
                        "cursorSpeed": 62, "cameraSpeed": 31}
        for line in self.session.stdout:
            if line.strip() == ".":
                return
            k, v = line.rstrip("\r\n").split("=", 1)
            self.payload[k] = int(v) if v.isdecimal() else v
        raise AssertionError("settings session ended")

    def call(self, obj, method, args):
        if obj is self.globals["Key"] and method == "getCode":
            return self.key
        if obj is self.view:
            if method == "createTextField":
                self.view[args[0]] = {}
                return None
            if method == "attachMovie":
                symbol, name, depth = args
                assert symbol in ("SettingToggle", "GenericButton") and depth >= 600
                self.view[name] = {"_name": name, "symbol": symbol}
                return self.view[name]
            if method in self.methods:
                return self.run(method, *args)
        if obj is self.level:
            if method == "IsSavedGamePresent":
                return True
            if method == "IsGCluster":
                return False
            if method == "GetOptionsData":
                return self.payload.copy()
            if method == "SetOption":
                self.commands.append(args)
                self.session.stdin.write("%d %d\n" % tuple(args))
                self.session.stdin.flush()
                self.receive()
            if method == "SaveOptions":
                self.retail_saves += 1
        if method.startswith("__set__"):
            obj[method[7:]] = args[0]
        elif method.startswith("__get__"):
            return obj[method[7:]]
        elif method == "activate" and "items" in obj:
            index = (args[0] if args else 0) or 0
            obj["activeItem"] = obj["items"][index//2][index%2]
        return None

    def run(self, method, *args):
        pc, end, code = self.methods[method]
        r = [None, self.view, {}, {"initVars": {"screenWidth": 1280}, "offsetX": 0}]+[None]*8
        if method in ("_toggleOption", "_sliderChanged", "_itemPurchased"):
            r[1] = args[0]
        elif method == "_onMouseMove":
            r[2:5] = args
        elif args:
            r[2] = args[0]
        self.view["b_select"]["_y"] = 591
        s = []
        for _ in range(4000):
            if pc == end:
                assert not s, (method, len(s))
                return
            op, data, pc = code[pc]
            if op == 0x96:
                s.extend(pushed(data, self.pool, r))
            elif op == 0x87:
                r[data[0]] = s[-1]
            elif op == 0x4e:
                key, obj = s.pop(), s.pop()
                s.append(obj[key] if isinstance(obj, list) else obj.get(key))
            elif op == 0x4f:
                value, key, obj = s.pop(), s.pop(), s.pop()
                obj[key] = value
            elif op == 0x1c:
                s.append(self.globals[s.pop()])
            elif op == 0x52:
                key, obj, n = s.pop(), s.pop(), s.pop()
                s.append(self.call(obj, key, [s.pop() for _ in range(n)]))
            elif op == 0x53:
                assert s.pop() == "ItemMatrix"
                s.pop()
                assert s.pop() == 0
                s.append({})
            elif op == 0x42:
                s.append([s.pop() for _ in range(s.pop())])
            elif op in (0x17, 0x26):
                s.pop()
            elif op == 0x4c:
                s.append(s[-1])
            elif op == 0x12:
                s.append(not s.pop())
            elif op == 0x50:
                s.append(s.pop()+1)
            elif op == 0x4a:
                s.append(int(s.pop()))
            elif op in (0x99, 0x9d):
                if op == 0x99 or s.pop():
                    pc += int.from_bytes(data, "little", signed=True)
            elif op == 0x3e:
                assert len(s) == 1, (method, len(s))
                return s.pop()
            elif op == 0x3a:
                key, obj = s.pop(), s.pop()
                obj.pop(key, None)
                s.append(True)
            else:
                b, a = s.pop(), s.pop()
                if op in (0x49, 0x66):
                    s.append((a is b) if isinstance(a, dict) else a == b)
                elif op == 0x48:
                    s.append(a < b)
                elif op == 0x47:
                    s.append(str(a)+str(b) if isinstance(a, str) or isinstance(b, str) else a+b)
                elif op == 0x0a:
                    s.append(a+b)
                elif op == 0x0b:
                    s.append(a-b)
                elif op == 0x0d:
                    s.append(a/b)
                elif op == 0x0c:
                    s.append(a*b)
                elif op == 0x64:
                    s.append(a >> b)
                elif op == 0x11:
                    s.append(bool(a or b))
                else:
                    raise AssertionError((method, op))
        raise AssertionError("nonterminating handler")

    def press(self, name):
        items = self.view["_list"]
        target = self.view[name]
        assert target["_visible"] and any(target is obj for row in items["items"] for obj in row), name
        items["activeItem"] = target
        self.run("_itemSelected")


def exercise(data, actions, runner):
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp)/"effects.ini"
        original = b"[Visuals]\r\nMask=32767\r\nBloom=0\r\n[Strength]\r\nContact=100\r\n[Other]\r\nCustom=keep\r\n"
        path.write_bytes(original)
        screen=Path(temp)/"AppSettings.ini"
        launch=(b"[Renderer]\r\nWindowWidth=2560 ; keep\r\nWindowHeight=1440\r\n"
                b"WindowDisplayMode=1\r\nAdapterIndex=0\r\nAntiAliasing=1\r\n"
                b"GroundingShadowQuality=3\r\nDynamicShadowQuality=3\r\n[Launcher]\r\nLanguage=4\r\n")
        screen.write_bytes(launch)
        env = dict(os.environ, EM2DX_TEST_INI=str(path), EM2DX_TEST_DISPLAY=str(screen))
        with subprocess.Popen([runner, "--options-session"], env=env, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True) as proc:
            try:
                m = Movie(data, actions, proc)
                v = m.view
                if m.payload.get("pg")==9:
                    assert v["t_title"]["text"] == "Paused"
                    assert [v[key]["label"] for key in ("z6","z7","z8","z9","z4","z5")] == [
                        "Resume Game","Map & Quests","Split Screen","Host Online","Options","Quit Game"]
                    def key(code, down=True, delegate=False):
                        m.key = code
                        if down:
                            m.run("onKeyDown")
                        if delegate:
                            m.run("_itemSelected")
                        m.run("onKeyUp")
                    assert not any(obj.get("_visible") and obj.get("label") in
                                   ("Penny Arcade","Pin Board","Pin Trader","Pin Offer")
                                   for obj in v.values() if isinstance(obj,dict))
                    assert v["b_back"]["label"]=="Resume"
                    key(98, down=False)
                    assert m.payload["pg"]==9 and not m.level.get("dg")
                    v["_list"]["activeItem"]=v["z8"]
                    key(65)  # Menu Accept from Space, Enter or A

                    assert v["t_title"]["text"] == "Split Screen"
                    assert v["z7"]["label"] == "Keyboard + Mouse / Pad 1"
                    assert v["z9"]["label"] == "None"
                    assert "Player 2" in v["h2"]["htmlText"]
                    assert not v["z4"]["_visible"] and not v["z5"]["_visible"]
                    v["_list"]["activeItem"]=v["z9"]
                    key(65, delegate=True)

                    assert v["z9"]["label"] == "Controller 1" and not v["z5"]["_visible"]
                    assert v["z7"]["label"] == "Keyboard + Mouse"
                    m.press("z9")
                    assert v["z9"]["label"] == "Controller 2"
                    m.press("z9")
                    assert v["z9"]["label"] == "None"
                    key(66)
                    assert v["t_title"]["text"]=="Paused" and not m.level.get("dg")
                    for code, item, intent in [(98,None,1),(66,None,1),(65,"z6",1),
                                               (65,"z7",2),(65,"z5",3)]:
                        if item:
                            v["_list"]["activeItem"]=v[item]
                        key(code)
                        assert m.level["dg"]==intent and m.payload["exit"]
                        m.call(m.level,"SetOption",[150,23])
                        m.run("_showGeneralOptions")

                    m.press("z4")
                    assert m.retail_saves == 0 and path.read_bytes() == original
                assert v["z3"]["label"] == "em2dx"
                assert v["slider_music"]["position"] == 44
                def button_positions():
                    return [(v[k]["_x"],v[k]["_y"]) for k in
                            ["b_tvsettings","b_controller","b_reset",*(f"z{i}" for i in range(3,10))]]
                positions = button_positions()
                m.press("z3")
                def home():
                    assert button_positions() == positions
                    assert not any(v[k]["_visible"] for k in ("b_tvsettings","b_controller","b_reset","z3"))
                    assert m.commands[-1] == [150, 8]
                    assert v["t_title"]["text"] == "em2dx"
                    assert v["b_back"]["label"] == "Cancel"
                    items = v["_list"]["items"]
                    assert [[w["label"] for w in row] for row in items] == [
                        ["Game & Video","World & Gameplay"], ["Lighting","Atmosphere"],
                        ["Materials","Image"], ["Input & Access","Apply"]]
                    assert all(w["_visible"] for row in items for w in row)
                    assert len({(w["_x"],w["_y"]) for row in items for w in row}) == 8
                    assert not any(w["_visible"] for w in v["widgets"][:9])
                home()
                m.press("z11")
                def world():
                    assert v["t_title"]["text"]=="World & Gameplay"
                    assert [[w["label"] for w in row] for row in v["_list"]["items"]] == [
                        ["World Effects","Gameplay"],["Surface Effects","Particle Effects"],
                        ["Light Sources","Ink & Extras"],["Lights & Ink","Apply"]]
                def lights():
                    assert v["t_title"]["text"]=="Lights & Ink"
                    assert [[w["label"] for w in row] for row in v["_list"]["items"]] == [
                        ["Action Lights","Scene Lights"],["Light Range","Light Color"],["Jump Splashes","Apply"]]
                world()
                m.press("z11")
                def gameplay():
                    rows=v["_list"]["items"]
                    assert [r[0]["label"] for r in rows[:5]]==[
                        "New Game+ TV","Arcade Cabinets","Pin Trader","Pin Award Alerts","Ally Paint"]
                    return rows
                for row in gameplay()[:4]:
                    m.press(row[0]["_name"])
                m.press("z8")
                assert v["t_title"]["text"]=="Ally Paint (offline)"
                toggle=v["_list"]["items"][0][0]
                assert toggle["state"]
                m.press(toggle["_name"])
                for button,caption,values in (
                    ("z6","Paint Power",[125,150,175,200,50,75,100,125]),
                    ("z7","Added Slow",[125,150,175,200,0,25,50,75,100,125])):
                    for n in values:
                        m.press(button)
                        assert v[button]["label"]==f"{caption}  {n}%"
                m.run("_goBack")
                assert not any(r[0]["state"] for r in gameplay()[:4])
                m.press("z5")
                assert all(r[0]["state"] for r in gameplay()[:4])
                m.press("z8")
                assert not toggle["state"] and v["z6"]["label"].endswith("125%")
                m.press("z5")
                assert toggle["state"] and all(v[k]["label"].endswith("100%") for k in ("z6","z7"))
                m.run("_goBack")
                gameplay()
                m.run("_goBack")
                world()
                print("Ally paint, slowdown, independent defaults and gameplay switches passed")
                for button in ("z6","z7","z8","z9"):
                    m.press(button)
                    rows=v["_list"]["items"]
                    assert len(rows)==6
                    for row in rows[:5]:
                        assert row[0]["state"]
                        m.press(row[0]["_name"])
                    m.run("_goBack")
                    world()
                    m.press(button)
                    assert not any(row[0]["state"] for row in v["_list"]["items"][:5])
                    m.press("z5")
                    assert all(row[0]["state"] for row in v["_list"]["items"][:5])
                    m.run("_goBack")
                    world()
                m.press("z4")
                lights()
                for button in ("z6","z7","z8","z9","z4"):
                    m.press(button)
                    sliders=("slider_sfx","slider_music","slider_cursor","slider_camera")
                    for index,s in enumerate(sliders):
                        assert v[s]["position"]==50
                        v[s]["position"]=index*33
                        m.run("_sliderChanged", {"slider":v[s]})
                    m.run("_goBack")
                    lights()
                    m.press(button)
                    assert [v[s]["position"] for s in sliders]==[0,33,66,99]
                    if button=="z4":
                        assert m.payload["splash"]==int.from_bytes(bytes([0,33,66,99]),"little")
                    m.press("z5")
                    assert all(v[s]["position"]==50 for s in sliders)
                    m.run("_goBack")
                    lights()
                m.run("_goBack")
                world()
                assert path.read_bytes()==original
                m.press("z10")
                assert v["t_title"]["text"]=="World Effects"
                effects=v["_list"]["items"]
                assert [row[0]["label"] for row in effects[:5]]==[
                    "Reflections","Character Shadows","Contact Shadows","Voxel Lighting","Water Droplets"]
                initial=m.payload["bits"]
                for i,row in enumerate(effects[:5]):
                    m.press(row[0]["_name"])
                    assert (m.payload["bits"]^initial)==((2<<i)-1)<<17
                m.press("z5")
                assert m.payload["bits"]==initial
                m.run("_goBack")
                world()
                m.run("_goBack")
                home()
                m.press("z10")
                assert v["t_title"]["text"] == "Game & Video"
                def game_values():
                    rows=v["_list"]["items"]
                    assert len(rows)==5 and all(w["_visible"] for row in rows for w in row)
                    return [rows[0][0]["state"], rows[1][0]["state"],
                            *(w["label"] for row in rows[2:4] for w in row)]
                def online_values():
                    assert m.view["t_title"]["text"]=="Online Co-op"
                    rows=m.view["_list"]["items"]
                    assert len(rows)==5 and all(w["_visible"] for row in rows for w in row)
                    assert [row[0]["label"] for row in rows[:2]]==["Auto Open Steam Invites","Network Stats on Pause"]
                    return [rows[0][0]["state"],rows[1][0]["state"],*(w["label"] for row in rows[2:4] for w in row)]
                initial_online=[True,False,"Friends Only","Sync  60 Hz","Retry  60 s","Join Camera On"]
                edited_online=[False,True,"Invite Only","Sync  90 Hz","Retry  90 s","Join Camera Off"]
                def change_online():
                    m.press("z7")
                    assert online_values()==initial_online
                    for row in m.view["_list"]["items"][:2]:
                        m.press(row[0]["_name"])
                    for name in ("z6","z7","z9"):
                        m.press(name)
                    for budget in (90,120,180,30,60,90):
                        m.press("z8")
                        assert online_values()[4]==f"Retry  {budget} s"
                    assert online_values()==edited_online
                    m.run("_goBack")
                def custom_cap():
                    m.press("z6")
                    rows=m.view["_list"]["items"]
                    assert [[w["label"] for w in row if w["_visible"]] for row in rows]==[
                        ["Next Preset","Unlocked"],["-10 FPS","+10 FPS"],["-1 FPS","+1 FPS"],["Apply","Defaults"]]
                    def title(): return m.view["t_title"]["text"]
                    assert title()=="FPS  Unlocked"
                    m.press("z8")
                    assert title()=="FPS  59"
                    for _ in range(6): m.press("z6")
                    assert title()=="FPS  15"
                    m.press("z10")
                    assert title()=="FPS  30"
                    m.press("z11")
                    assert title()=="FPS  Unlocked"
                    m.press("z7")
                    assert title()=="FPS  70"
                    m.press("z5")
                    assert title()=="FPS  Unlocked"
                    for _ in range(10): m.press("z10")
                    assert title()=="FPS  144"
                    for _ in range(3): m.press("z8")
                    assert title()=="FPS  141"
                    m.run("_goBack")
                    assert game_values()[2]=="FPS  141"
                defaults=[True,True,"FPS  Unlocked","Online Co-op","Side by Side (restart)","V-Sync Off (restart)"]
                assert game_values()==defaults
                for row in v["_list"]["items"][:2]:
                    m.press(row[0]["_name"])
                custom_cap()
                for k in ("z8","z9"):
                    m.press(k)
                change_online()
                changed=[False,False,"FPS  141","Online Co-op","Top/Bottom (restart)","V-Sync On (restart)"]
                assert game_values()==changed
                m.run("_goBack")
                home()
                m.press("z10")
                assert game_values()==changed and path.read_bytes()==original
                m.press("z5")
                assert game_values()==defaults
                m.press("z7")
                assert online_values()==edited_online
                m.press("z5")
                assert online_values()==initial_online
                m.run("_goBack")
                change_online()
                custom_cap()
                m.run("_goBack")
                m.run("_goBack")
                assert path.read_bytes()==original
                m.press("z3")
                home()
                # Independent of the schema in visual_options.hpp. The order
                # here comes from the renderer feature bits.
                screens = [
                    ("z6", "Lighting", [16, 5, 12, 13, 2]),
                    ("z7", "Atmosphere", [0, 1, 4, 11, 10]),
                    ("z8", "Materials", [3, 6, 8, 9, 14]),
                    ("z9", "Image", [15, 7]),
                ]
                for name, heading, bits in screens:
                    m.press(name)
                    assert button_positions() == positions
                    assert v["t_title"]["text"] == heading
                    assert v["b_back"]["label"] == "Back"
                    rows = v["_list"]["items"]
                    assert len(rows) == (5 if heading == "Image" else 6)
                    assert [w["label"] for w in rows[-1]] == ["Apply", "Defaults"]
                    assert all(w["_visible"] and w["label"] for row in rows for w in row)
                    for row, bit in zip(rows, bits):
                        assert row[0] is row[1]
                        mask = m.payload["bits"]
                        assert bool(mask & (1 << bit)) == bool(row[0]["state"])
                        m.press(row[0]["_name"])
                        assert (m.payload["bits"] ^ mask) == 1 << bit
                    if heading != "Image":
                        bits_before = m.payload["bits"]
                        m.run("_goBack")
                        home()
                        assert v["_list"]["activeItem"] is v[name], heading
                        assert m.payload["bits"] == bits_before and path.read_bytes() == original
                assert v["z6"]["label"]=="Textures" and v["z7"]["label"]=="Effect Strengths"
                def display_values():
                    assert v["t_title"]["text"]=="Display (restart)"
                    assert len(v["_list"]["items"])==4
                    return [v[k]["label"] for k in ("z10","z11","z6","z7","z8","z9")]
                assert v["z9"]["label"]=="Display"
                m.press("z9")
                assert display_values()==["Fullscreen","Display  1","2560 x 1440","Game AA On","Dynamic  High","Ground  High"]
                m.press("z10")
                assert display_values()[2]=="Desktop  2560x1440"
                assert v["_list"]["items"][1]==[v["z7"]]*2
                m.press("z11")
                assert display_values()[2]=="Desktop  1920x1080"
                m.press("z10")
                assert display_values()[:3]==["Windowed","Display  2","1920 x 1080"]
                for k in ("z6","z7","z8","z9","z9"):
                    m.press(k)
                assert display_values()[2:]==["1024 x 768","Game AA Off","Dynamic  Off","Ground  Low"]
                m.run("_goBack")
                assert v["_list"]["activeItem"] is v["z9"]
                m.press("z9")
                assert display_values()[2]=="1024 x 768"
                m.press("z5")
                assert display_values()==["Borderless","Display  1","Desktop  2560x1440","Game AA On","Dynamic  High","Ground  High"]
                m.run("_goBack")
                assert screen.read_bytes()==launch
                def lenses(movie):
                    assert movie.view["t_title"]["text"]=="Field of View"
                    rows=movie.view["_list"]["items"]
                    assert len(rows)==3 and all(w["_visible"] for row in rows for w in row)
                    return [w["label"] for row in rows[:2] for w in row]
                lens_defaults=[s+"  Default" for s in ("Solo","Online","Split P1","Split P2")]
                lens_changed=["Solo  +5 deg","Online  +10 deg","Split P1  +15 deg","Split P2  +20 deg"]
                assert v["z8"]["label"]=="Field of View"
                m.press("z8")
                assert lenses(m)==lens_defaults
                for deg in range(5,31,5):
                    m.press("z6")
                    assert lenses(m)==[f"Solo  +{deg} deg"]+lens_defaults[1:]
                m.press("z6")
                assert lenses(m)==lens_defaults
                m.press("z7")
                m.press("z5")
                assert lenses(m)==lens_defaults
                m.press("z9")
                m.run("_goBack")
                assert v["t_title"]["text"]=="Image"
                assert v["_list"]["activeItem"] is v["z8"]
                def textures():
                    assert v["t_title"]["text"]=="Textures (restart)"
                    rows=v["_list"]["items"]
                    assert all(w["_visible"] for row in rows for w in row)
                    return [w["label"] for row in rows[:-1] for w in row]
                m.press("z6")
                texture_defaults=["16x AF","Upscale Both","Cache  320 MB","Stream  High"]
                assert textures()==texture_defaults
                for label in ("Trilinear","2x AF","4x AF","8x AF","16x AF","Trilinear"):
                    m.press("z6")
                    assert textures()[0]==label
                m.press("z7")
                assert textures()==["Trilinear","Upscale Off"]
                assert not v["z8"]["_visible"] and not v["z9"]["_visible"]
                for mode in ("Upscale Actors","Upscale Scenery","Upscale Both"):
                    m.press("z7")
                    assert textures()[1:]==[mode]+texture_defaults[2:]
                for cache in (512,768,1024,128,256,320,512):
                    m.press("z8")
                    assert textures()[2]==f"Cache  {cache} MB"
                for speed in ("Max","Low","Medium","High","Max"):
                    m.press("z9")
                    assert textures()[3]==f"Stream  {speed}"
                m.run("_goBack")
                m.press("z7")
                assert v["t_title"]["text"]=="Effect Strengths" and len(v["_list"]["items"])==3
                for slot, slider in enumerate(("slider_sfx","slider_music","slider_cursor","slider_camera")):
                    level = 15 + 20*slot
                    v[slider]["position"] = level
                    m.run("_sliderChanged", {"slider":v[slider]})
                    assert v[slider]["label"].endswith(f"{level}%")
                    assert (m.payload["bits"] >> (32+8*slot)) & 255 == level
                assert path.read_bytes() == original
                visual_bits = m.payload["bits"]
                m.run("_goBack")
                assert v["t_title"]["text"]=="Image" and v["z6"]["label"]=="Textures"
                assert v["_list"]["activeItem"] is v["z7"]
                m.run("_goBack")
                home()
                assert v["_list"]["activeItem"] is v["z9"]
                def inputs():
                    assert v["t_title"]["text"]=="Input & Access"
                    assert [[w["label"] for w in row] for row in v["_list"]["items"]] == [
                        ["Face & Bumpers","D-pad & Clicks"],["Controller 1","Controller 2"],
                        ["Controller 3","Controller 4"],["Accessibility","Vibration"]]
                def pad_values():
                    rows=v["_list"]["items"]
                    assert len(rows)==5 and all(w["_visible"] for row in rows for w in row)
                    return [rows[0][0]["state"],rows[1][0]["state"],
                            *(w["label"] for row in rows[2:4] for w in row)]
                stock=[False,False,"L Dead Zone  20%","R Dead Zone  20%","Triggers","Sticks & Icons"]
                custom=[True,True,"L Dead Zone  25%","R Dead Zone  25%","Triggers","Sticks & Icons"]
                m.press("z4")
                inputs()
                m.press("z5")
                sliders=("slider_sfx","slider_music","slider_cursor","slider_camera")
                assert v["t_title"]["text"]=="Vibration"
                for i,key in enumerate(sliders):
                    assert v[key]["label"]==f"Controller {i+1}  100%"
                    v[key]["position"]=i*25
                    m.run("_sliderChanged", {"slider":v[key]})
                    assert v[key]["label"]==f"Controller {i+1}  {i*25}%"
                assert m.payload["bits"] == visual_bits and path.read_bytes()==original
                m.press("z5")
                assert all(v[key]["position"]==100 for key in sliders)
                v["slider_sfx"]["position"]=0
                m.run("_sliderChanged", {"slider":v["slider_sfx"]})
                m.run("_goBack")
                inputs()
                m.press("z10")
                for i in range(4):
                    assert v["z4"]["label"]==f"Controller {i+1}"
                    assert v["z10"]["label"]=="A sends A"
                    assert all(w["_visible"] for row in v["_list"]["items"] for w in row)
                    m.press("z10")
                    assert v["z10"]["label"]=="* A sends A"
                    m.press("z9")
                    assert v["z10"]["label"]=="A sends RB" and v["z9"]["label"]=="RB sends A"
                    m.press("z8")
                    m.press("z4")
                assert v["z10"]["label"]=="A sends RB"
                m.press("z5")
                assert v["z10"]["label"]=="A sends A"
                m.press("z4")
                assert v["z10"]["label"]=="A sends RB"
                m.run("_goBack")
                inputs()
                for i in range(4):
                    m.press(f"z{6+i}")
                    assert v["t_title"]["text"]==f"Controller {i+1}"
                    assert pad_values()==stock
                    for keyname in ("b_inverty","b_subtitles","z6","z7","z8"):
                        m.press(keyname)
                    assert v["t_title"]["text"]=="Triggers"
                    rows=v["_list"]["items"]
                    assert len(rows)==4 and all(w["_visible"] for row in rows for w in row)
                    assert rows[0][0]["label"]=="Swap LT and RT" and not v["b_inverty"]["state"]
                    def travel():
                        return [v["z"+str(j)]["label"] for j in range(6,10)]
                    default_travel=["LT Start  0%","LT Full  100%","RT Start  0%","RT Full  100%"]
                    assert travel()==default_travel
                    for keyname in ("b_inverty","z6","z7","z8","z9","z9"):
                        m.press(keyname)
                    assert travel()==["LT Start  5%","LT Full  95%","RT Start  5%","RT Full  90%"]
                    assert v["b_inverty"]["state"]
                    m.press("z5")
                    assert travel()==default_travel and not v["b_inverty"]["state"]
                    m.press("z9")
                    m.run("_goBack")
                    assert v["t_title"]["text"]==f"Controller {i+1}" and pad_values()==custom
                    m.press("z9")
                    assert v["t_title"]["text"]==f"Sticks & Icons   {i+1}"
                    assert v["z6"]["label"]=="Icons  Auto"
                    for family in ("Xbox","PS4","PS5","Switch","Deck","Numbers","Auto","Xbox"):
                        m.press("z6")
                        assert v["z6"]["label"]=="Icons  "+family
                    assert v["z7"]["label"]=="Move  100%"
                    m.press("z7")
                    assert v["z7"]["label"]=="Move  110%"
                    assert v["z8"]["label"]=="Look X  100%" and v["z9"]["label"]=="Look Y  100%"
                    m.press("z8")
                    m.press("z9")
                    m.press("z9")
                    assert v["z8"]["label"]=="Look X  110%" and v["z9"]["label"]=="Look Y  125%"
                    m.press("z5")
                    assert v["z6"]["label"]=="Icons  Auto"
                    assert v["z7"]["label"]=="Move  100%"
                    assert v["z8"]["label"]=="Look X  100%" and v["z9"]["label"]=="Look Y  100%"
                    m.run("_goBack")
                    assert v["t_title"]["text"]==f"Controller {i+1}"
                    assert pad_values()==custom and path.read_bytes()==original
                    m.run("_goBack")
                    inputs()
                m.press("z6")
                assert pad_values()==custom
                m.press("z5")
                assert pad_values()==stock
                m.run("_goBack")
                m.press("z7")
                assert pad_values()==custom
                m.run("_goBack")
                m.press("z4")
                assert v["t_title"]["text"] == "Accessibility"
                rows = v["_list"]["items"]
                assert len(rows) == 6 and not v["z2"]["_visible"]
                chatter = rows[4][0]
                assert chatter["label"]=="Oswald Chatter" and rows[4][1]["label"]=="Pickups & Exits"
                m.press(rows[4][1]["_name"])
                assert v["t_title"]["text"]=="Pickups & Exits"
                remarks=v["_list"]["items"]
                assert len(remarks)==5
                assert [r[0]["label"] for r in remarks[:4]]==[
                    "Gus on Cloth Finds","Gus on Chest Finds","Mickey Exit Calls","Oswald Exit Calls"]
                for i,row in enumerate(remarks[:4]):
                    assert row[0] is row[1] and row[0]["_visible"] and row[0]["state"]
                    m.press(row[0]["_name"])
                    assert m.payload["remarks"]==15 & ~((2 << i)-1)
                    assert m.payload["voices"]==31 and m.payload["quakes"]==15
                m.press("z5")
                assert m.payload["remarks"]==15
                m.press("b_inverty")
                m.run("_goBack")
                assert m.payload["remarks"]==14 and v["t_title"]["text"]=="Accessibility"
                m.press(chatter["_name"])
                assert v["t_title"]["text"]=="Oswald Chatter"
                voice_rows=v["_list"]["items"]
                assert len(voice_rows)==6
                for i,row in enumerate(voice_rows[:5]):
                    assert row[0] is row[1] and row[0]["_visible"] and row[0]["state"]
                    m.press(row[0]["_name"])
                    assert m.payload["voices"] == 31 & ~((2 << i)-1)
                    assert m.payload["quakes"]==15 and m.payload["bits"]==visual_bits
                m.press("z5")
                assert m.payload["voices"]==31
                m.press("b_inverty")
                m.run("_goBack")
                assert m.payload["voices"]==30 and v["t_title"]["text"]=="Accessibility"
                rows=v["_list"]["items"]
                assert all(w["_visible"] and w["label"] for row in rows for w in row)
                assert [row[0]["label"] for row in rows[:4]] == [
                    "Quake Rumble", "Quake Sound", "Quake Camera Shake", "Mickey Quake Lines"]
                for i, row in enumerate(rows[:4]):
                    assert row[0] is row[1] and row[0]["state"]
                    m.press(row[0]["_name"])
                    assert m.payload["quakes"] == 15 & ~((2 << i)-1)
                    assert m.payload["bits"] == visual_bits
                m.press("z5")
                assert m.payload["quakes"] == 15 and m.payload["bits"] == visual_bits
                m.press("b_inverty")
                assert m.payload["quakes"] == 14
                m.run("_goBack")
                inputs()
                m.run("_goBack")
                home()
                m.press("z7")
                assert m.payload["quakes"] == 14 and path.read_bytes() == original
                m.run("_goBack")
                home()
                m.run("_goBack")
                assert m.payload["quakes"] == 15 and m.payload["voices"]==31 and m.payload["remarks"]==15
                assert path.read_bytes() == original and m.payload["bits"] == 0
                assert v["slider_music"]["position"] == 44 and v["b_tvsettings"]["label"] == "UI_ScreenSettings"
                assert v["b_tvsettings"]["_y"] == 431 and v["z3"]["_y"] == 469
                assert v["b_inverty"]["_visible"] and v["b_subtitles"]["_visible"]
                m.press("z3")
                m.press("z6")
                m.press("b_inverty")
                m.run("_goBack")
                m.press("z9")
                assert v["z6"]["label"]=="Textures" and not v["b_inverty"]["state"]
                m.press("z5")
                assert v["b_inverty"]["state"]
                m.press("z6")
                assert textures()==texture_defaults
                for key in ("z6","z8","z9","z7"): m.press(key)
                m.press("z5")
                assert textures()==texture_defaults
                for _ in range(4): m.press("z6")
                for key in ("z7","z7","z8","z9","z9"): m.press(key)
                changed_textures=["8x AF","Upscale Actors","Cache  512 MB","Stream  Low"]
                assert textures()==changed_textures
                m.run("_goBack")
                m.press("z8")
                assert lenses(m)==lens_defaults
                for i in range(4):
                    for _ in range(i+1): m.press(f"z{6+i}")
                assert lenses(m)==lens_changed
                m.run("_goBack")
                m.press("z7")
                assert v["slider_music"]["label"] == "Contact Shadows  100%"
                m.press("z5")
                assert v["slider_music"]["position"] == 50
                assert path.read_bytes() == original
                m.press("z4")
                assert m.payload["bits"] == 0 and m.retail_saves == 0
                committed = path.read_bytes()
                assert all(key in committed for key in
                           (b"Custom=keep",b"System=Classic",b"Mask=65535",b"Contact=50",b"Bloom=0",b"Anisotropy=8",b"Upscale=1",b"CacheMiB=512",b"WorkKi=256",b"[FieldOfView]",b"Solo=5",b"Online=10",b"SplitP1=15",b"SplitP2=20"))
                m.press("z3")
                m.press("z9")
                m.press("z6")
                assert textures()==changed_textures
                m.run("_goBack")
                m.run("_goBack")
                m.press("z6")
                assert not v["b_inverty"]["state"]
                m.run("_goBack")
                m.run("_goBack")
                m.press("b_tvsettings")
                assert v["_displayState"] == 2
                m.run("_goBack")
                assert v["_displayState"] == 1
                assert path.read_bytes() == committed
                m.press("z3")
                m.press("z4")
                inputs()
                m.press("z10")
                assert v["z10"]["label"]=="A sends A"
                for _ in range(4):
                    if v["z4"]["label"]=="Controller 2": break
                    m.press("z4")
                m.press("z10")
                m.press("z11")
                m.run("_goBack")
                m.press("z11")
                assert v["z4"]["label"]=="Controller 2"
                m.press("z6")
                m.press("z9")
                assert v["z6"]["label"]=="Left sends RS"
                m.run("_goBack")
                inputs()
                m.press("z5")
                assert all(v[key]["position"]==100 for key in sliders)
                v["slider_music"]["position"]=35
                m.run("_sliderChanged", {"slider":v["slider_music"]})
                m.run("_goBack")
                inputs()
                m.press("z7")
                assert pad_values()==stock
                m.press("b_subtitles")
                m.press("z6")
                m.press("z8")
                assert travel()==default_travel
                for keyname in ("b_inverty","z6","z6","z9","z9","z9"):
                    m.press(keyname)
                m.run("_goBack")
                m.press("z9")
                m.press("z8")
                for _ in range(3):
                    m.press("z6")
                m.run("_goBack")
                m.run("_goBack")
                m.press("z4")
                m.press("b_inverty")
                m.press("z0")
                m.press(v["_list"]["items"][4][1]["_name"])
                m.press("b_inverty")
                m.press("z0")
                m.run("_goBack")
                m.press(v["_list"]["items"][4][0]["_name"])
                m.press("b_inverty")
                m.run("_goBack")
                m.run("_goBack")
                inputs()
                m.run("_goBack")
                home()
                m.press("z5")
                assert m.payload["quakes"] == 10
                committed = path.read_bytes()
                assert b"GusCloth=0" in committed and b"MickeyExitCalls=0" in committed and b"GusChest=" not in committed
                assert b"OswaldRemarks=0" in committed and b"OswaldMagic=" not in committed
                assert b"QuakeRumble=0" in committed and b"QuakeCameraShake=0" in committed
                assert b"Custom=keep" in committed and b"QuakeSound=" not in committed
                m.press("z3")
                assert all(key in committed for key in (b"[Controller2]",b"FlipY=1",b"Vibration=35",b"MoveDeadZone=25",b"LookResponse=110",b"LookResponseY=100",b"ButtonIcons=3"))
                assert b"FaceLayout=" in committed and b"DirectionLayout=" in committed
                assert b"Controller1" not in committed and b"MoveResponse=" not in committed
                assert all(key in committed for key in (b"SwapTriggers=1",b"LTStart=10",b"LTFull=100",b"RTStart=0",b"RTFull=85"))
                assert committed.count(b"RTFull=")==1
                m.press("z4")
                m.press("z4")
                assert not v["b_inverty"]["state"] and not v["z0"]["state"]
                assert v["z1"]["state"]
                m.run("_goBack")
                inputs()
                m.run("_goBack")
                m.run("_goBack")
                m.press("z3")
                m.press("z10")
                assert game_values()==defaults
                for row in v["_list"]["items"][:2]:
                    m.press(row[0]["_name"])
                custom_cap()
                for k in ("z8","z9"):
                    m.press(k)
                change_online()
                m.run("_goBack")
                m.press("z11")
                m.press("z11")
                m.press("z8")
                m.press("b_inverty")
                m.press("z6")
                m.press("z7")
                m.press("z7")
                m.run("_goBack")
                m.run("_goBack")
                m.press("z4")
                m.press("z6")
                v["slider_sfx"]["position"]=73
                m.run("_sliderChanged", {"slider":v["slider_sfx"]})
                m.run("_goBack")
                m.run("_goBack")
                m.press("z10")
                m.press("b_inverty")
                m.press("z4")
                committed=path.read_bytes()
                assert all(key in committed for key in (b"Custom=keep",b"FrameLimit=141",b"OnlineHz=90",
                    b"InviteOnly=1",b"AutoInvite=0",b"PauseStats=1",b"JoinCamera=0",b"RetrySeconds=90",
                    b"OriginalGremlinNames=0",b"InkDrips=0",b"HorizontalSplit=1",b"VSync=1",b"Reflections=0",b"FriendlyPaint=0",b"AllyPaintPower=125",b"AllyPaintSlow=150",b"PaintLight=73"))
                m.press("z3")
                m.press("z10")
                assert game_values()==changed
                m.run("_goBack")
                m.run("_goBack")
                # Refuse to replace an existing staging file. Failed Apply
                # must keep the transaction open so the player can cancel.
                busy = Path(f"{path}.{proc.pid}.tmp")
                busy.write_bytes(b"busy")
                m.press("z3")
                m.press("z6")
                m.press("b_inverty")
                m.press("z4")
                assert v["t_title"]["text"] == "Save Failed"
                assert busy.read_bytes() == b"busy" and path.read_bytes() == committed
                m.run("_goBack")
                home()
                m.run("_goBack")
                assert m.payload["bits"] == 0
            finally:
                proc.stdin.close()
                proc.wait(timeout=5)
            assert proc.returncode == 0
        for choice in ("z8","z9","back"):
            with subprocess.Popen([runner, "--options-session"],env=dict(env, EM2DX_TEST_UPDATE="1"),
                                  stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as proc:
                try:
                    update = Movie(data, actions, proc)
                    view = update.view
                    if update.payload.get("pg")==9:
                        update.press("z4")
                    assert view["z3"]["label"] == "EM2DX Update"
                    update.press("z3")
                    assert view["t_title"]["text"] == "EM2DX  1.2.3"
                    assert [[w["label"] for w in row] for row in view["_list"]["items"]] == [
                        ["Install on Exit","Later"]]
                    if choice=="back":
                        update.run("_goBack")
                    else:
                        update.press(choice)
                    # No helper in this session. A failed queue must still leave settings usable.
                    assert view["t_title"]["text"] == ("Download Failed" if choice=="z8" else "em2dx")
                    update.run("_goBack")
                    assert view["z3"]["label"] == ("EM2DX Update" if choice=="z8" else "em2dx")
                finally:
                    proc.stdin.close()
                    proc.wait(timeout=5)
        print("Update prompt, decline, back and failed download recovery passed")
        if not any(cmd == (150,23) or cmd == [150,23] for cmd in m.commands):
            with subprocess.Popen([runner, "--options-session"], env=env, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True) as proc:
                try:
                    online = Movie(data, actions, proc, online=True)
                    view = online.view
                    assert view["t_title"]["text"] == "Online Multiplayer"
                    assert {w["label"] for row in view["_list"]["items"] for w in row} == {
                        "Host Game","Join Game","Host Public","Public Games"}
                    online.press("z8")
                    assert view["z6"]["label"] == "Test 1"
                    online.press("z6")
                    assert view["z6"]["label"] == "Test 2"
                    online.press("z8")
                    assert online.payload["queued"] == 12 and online.level["dxResume"]
                finally:
                    proc.stdin.close()
                    proc.wait(timeout=5)
            with subprocess.Popen([runner, "--options-session"], env=env, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, text=True) as proc:
                try:
                    online = Movie(data, actions, proc, online=True)
                    online.press("z6")
                    assert online.payload["queued"] == 11 and online.level["dxResume"]
                finally:
                    proc.stdin.close()
                    proc.wait(timeout=5)
        # Re-open the committed configuration in a new game process and
        # verify the original four pages remain reachable without the hooks.
        env["EM2DX_TEST_NO_QUAKES"]="1"
        with path.open("ab") as extra:
            extra.write(b"\r\n[Controller4]\r\nLookResponse=150\r\nLTStart=50\r\nLTFull=45\r\nRTStart=3\r\nRTFull=85\r\nSwapTriggers=2\r\n")
        with subprocess.Popen([runner, "--options-session"], env=env, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True) as proc:
            try:
                m = Movie(data, actions, proc)
                assert m.payload["quakes"] == 10 and m.payload["voices"]==30 and m.payload["remarks"]==10
                if m.payload.get("pg")==9:
                    m.press("z4")
                m.press("z3")
                m.press("z10")
                assert not m.view["b_inverty"]["state"]
                m.run("_goBack")
                m.press("z9")
                assert m.view["z6"]["label"]=="Textures"
                m.press("z6")
                assert [m.view[k]["label"] for k in ("z6","z7","z8","z9")]==changed_textures
                m.run("_goBack")
                m.press("z8")
                assert lenses(m)==lens_changed
                m.run("_goBack")
                m.run("_goBack")
                m.press("z10")
                assert m.view["z6"]["label"]=="FPS  141" and m.view["z7"]["label"]=="Online Co-op"
                m.press("z7")
                assert online_values()==edited_online
                m.run("_goBack")
                assert m.view["z8"]["label"]=="Top/Bottom (restart)" and m.view["z9"]["label"]=="V-Sync On (restart)"
                m.run("_goBack")
                m.press("z11")
                m.press("z4")
                m.press("z6")
                assert m.view["slider_sfx"]["position"]==73
                m.run("_goBack")
                m.run("_goBack")
                m.press("z11")
                assert m.view["b_inverty"]["state"]  # New Game+ TV remains enabled
                m.press("z8")
                assert not m.view["b_inverty"]["state"]
                assert m.view["z6"]["label"]=="Paint Power  125%"
                assert m.view["z7"]["label"]=="Added Slow  150%"
                m.run("_goBack")
                m.run("_goBack")
                m.press("z10")
                assert not m.view["b_inverty"]["state"]
                assert m.payload["bits"] & (1<<17) and m.payload["bits"] & (1<<22)
                m.run("_goBack")
                m.run("_goBack")
                assert m.view["z6"]["label"] == "Lighting"
                assert not any(w["label"] == "Accessibility" for row in m.view["_list"]["items"] for w in row)
                m.press("z4")
                assert not m.view["z4"]["_visible"]
                assert m.view["_list"]["items"][-1] == [m.view["z5"]]*2
                m.press("z5")
                assert [m.view[k]["position"] for k in sliders]==[100,35,100,100]
                m.run("_goBack")
                m.press("z10")
                m.press("z4")
                assert m.view["z10"]["label"]=="Cross sends Circle"
                m.run("_goBack")
                m.press("z11")
                assert m.view["z9"]["label"]=="R3 sends Left"
                m.run("_goBack")
                m.press("z9")
                m.press("z8")
                assert [m.view[f"z{i}"]["label"] for i in range(6,10)]==default_travel
                assert not m.view["b_inverty"]["state"]
                m.run("_goBack")
                m.press("z9")
                assert m.view["z8"]["label"]=="Look X  150%" and m.view["z9"]["label"]=="Look Y  150%"
                m.run("_goBack")
                m.run("_goBack")
                m.press("z7")
                assert m.view["b_subtitles"]["state"] and not m.view["b_inverty"]["state"]
                assert m.view["z6"]["label"]=="L Dead Zone  25%" and m.view["z9"]["label"]=="Sticks & Icons"
                m.press("z8")
                assert m.view["b_inverty"]["state"]
                assert [m.view[f"z{i}"]["label"] for i in range(6,10)]==[
                    "L2 Start  10%","L2 Full  100%","R2 Start  0%","R2 Full  85%"]
                m.run("_goBack")
                m.press("z9")
                assert m.view["z6"]["label"]=="Icons  PS5"
                assert m.view["z8"]["label"]=="Look X  110%" and m.view["z9"]["label"]=="Look Y  100%"
                m.run("_goBack")
                m.run("_goBack")
                m.run("_goBack")
                m.press("z6")
                assert not m.view["b_inverty"]["state"]
                m.run("_goBack")
                m.run("_goBack")
                assert not m.payload["bits"]
            finally:
                proc.stdin.close()
                proc.wait(timeout=5)
            assert proc.returncode == 0
        assert screen.read_bytes()==launch
        # Exercise the actual Apply/Back commands and focus lists on both
        # installed movies, including a fresh Options session after Save.
        with subprocess.Popen([runner, "--options-session"], env=env, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True) as proc:
            try:
                m = Movie(data, actions, proc)
                v = m.view
                if m.payload.get("pg")==9:
                    m.press("z4")
                for k in ("z3","z9","z9","z7","z4"):
                    m.press(k)
                assert v["t_title"]["text"]=="Save for next launch?"
                assert [v[k]["label"] for k in ("z4","z5")]==["Save","Revert"]
                m.run("_goBack")
                assert display_values()[3]=="Game AA Off" and screen.read_bytes()==launch
                m.press("z4")
                m.press("z5")
                assert display_values()[3]=="Game AA On"
                for k in ("z7","z4","z4"):
                    m.press(k)
                assert screen.read_bytes()==launch.replace(b"Aliasing=1",b"Aliasing=0")
                for k in ("z3","z9","z9","z5"):
                    m.press(k)
                assert v["t_title"]["text"]=="Reset Display"
                assert v["_list"]["items"]==[[v["z6"],v["z7"]]]
                assert [v[k]["label"] for k in ("z6","z7")]==["Previous","Defaults"]
                assert all(not v[k]["_visible"] for k in ("z4","z5","z8","z9","z10","z11"))
                m.press("z6")
                assert display_values()[3]=="Game AA On" and screen.read_bytes()!=launch
                m.press("z4")
                m.press("z4")
                assert screen.read_bytes()==launch
                print("Display review, Back, Revert, Save, Previous and focus rows OK")
            finally:
                proc.stdin.close()
                proc.wait(timeout=5)
            assert proc.returncode==0
        del env["EM2DX_TEST_DISPLAY"]
        env["EM2DX_TEST_NO_LENS"]="1"
        with subprocess.Popen([runner, "--options-session"], env=env, stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True) as proc:
            try:
                m = Movie(data, actions, proc)
                if m.payload.get("pg")==9:
                    m.press("z4")
                m.press("z3")
                m.press("z9")
                assert not m.view["z8"]["_visible"] and len(m.view["_list"]["items"])==4
                m.press("z7")
                assert m.view["t_title"]["text"]=="Effect Strengths"
            finally:
                proc.stdin.close()
                proc.wait(timeout=5)
            assert proc.returncode==0
    print("Options session, 4 vibration sliders, 4 controller profiles, separate look axes, trigger travel and swap, button swaps, online privacy, invites, network stats, sync rate, four FOV profiles, display modes, adapters, resolution, AA, both shadows, custom FPS, texture filtering, 2x upscale, cache, stream rate and game settings, 4 sliders, preview, cancel, defaults, apply, restart, fallback and TV navigation OK")

