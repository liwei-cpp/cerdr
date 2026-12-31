"""设置窗口怎样修改 settings.json：只改这一项，别的内容和注释都在。用法见 protocol_lab.py。"""
import os, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # -I 不会加入这个目录
from protocol_lab import OwnServer, main, soon


def read(s):
    path = s.config + "/settings.json"
    return open(path).read() if os.path.exists(path) else None


def put(s, c, text, **want):
    s.write("settings.json", text)
    soon("读到设置", lambda: all(c.req("catalog.get")["settings"].get(k) == v for k, v in want.items()))


def test_set(_):
    with OwnServer() as s:
        c = s.client()
        now = lambda: c.req("catalog.get")["settings"]
        assert "focus" not in now() and "sounds" not in now()
        assert c.req("settings.set", name="focus", value=None) == {} and read(s) is None, "本来就是默认的，不必写"
        assert c.req("settings.set", name="focus", value="hover") == {}
        assert now()["focus"] == "hover", "应答时已经生效"
        assert read(s) == '{\n  "focus": "hover"\n}\n', read(s)
        assert c.req("settings.set", name="sounds", value=False) == {} and now()["sounds"] is False
        assert c.req("settings.set", name="focus", value="click") == {}
        assert read(s) == '{\n  "sounds": false,\n  "focus": "click"\n}\n', read(s)
        assert c.req("settings.set", name="focus", value=None) == {} and "focus" not in now()
        assert read(s) == '{\n  "sounds": false\n}\n', read(s)
        assert c.req("settings.set", name="sounds", value=None) == {}
        assert read(s) == "{}\n" or read(s) == "{\n  \n}\n", repr(read(s))


def test_keeps_comments(_):
    with OwnServer() as s:
        c = s.client()
        before = '''{
  // "focus": "hover" 是鼠标移过去就能输入
  "newMenu": [{ "title": "看", "command": "less" }],  // 常用的
  "focus": "hover",  // 试一试
  "theme": "light",
  "sounds": false  // 上班时间
}
'''
        put(s, c, before, focus="hover")
        assert c.req("settings.set", name="focus", value="click") == {}
        assert read(s) == before.replace('  "focus": "hover",', '  "focus": "click",'), read(s)
        assert c.req("settings.set", name="focus", value=None) == {}
        assert read(s) == before.replace('  "focus": "hover",  // 试一试', "  // 试一试"), read(s)
        assert c.req("settings.set", name="sounds", value=None) == {}
        now = c.req("catalog.get")["settings"]
        assert "sounds" not in now and now["theme"] == "light"
        assert read(s) == before.replace('  "focus": "hover",  // 试一试', "  // 试一试").replace('"light",', '"light"').replace("  \"sounds\": false  //", "    //"), read(s)

        # 最后一项和前面的逗号之间有注释
        put(s, c, '{\n  "theme": "light",  // 白天\n  "focus": "hover"\n}\n', theme="light", focus="hover")
        assert c.req("settings.set", name="focus", value=None) == {}
        assert read(s) == '{\n  "theme": "light"  // 白天\n}\n', read(s)


def test_refuses(_):
    with OwnServer() as s:
        c = s.client()
        for name, value in (("theme", "light"), ("nothing", 1), ("focus", "somewhere"), ("focus", True), ("sounds", "a.wav"), ("sounds", {"done": False})):
            r = c.req("settings.set", name=name, value=value)
            assert r.get("code") == "bad_request", (name, value, r)
        assert "“click”，或者“hover”" in c.req("settings.set", name="focus", value="somewhere")["message"]
        assert read(s) is None

        # 写好的内容不能丢
        own = '{ "sounds": { "done": false } }\n'
        put(s, c, own, sounds={"done": False})
        for value in (False, None):
            assert c.req("settings.set", name="sounds", value=value)["code"] == "bad_request"
        assert read(s) == own
        # 有语法错误时不修改
        s.write("settings.json", "{ 1 }")
        r = c.req("settings.set", name="focus", value="hover")
        assert r["code"] == "bad_request" and "settings.json" in r["message"] and read(s) == "{ 1 }", r
        s.write("settings.json", '{ "focus": "mouse" }')
        soon("说明写错了", lambda: any("focus" in p and "“click”" in p for p in c.req("catalog.get")["problems"]))


if __name__ == "__main__":
    main(globals())
