"""Names and arguments outside ASCII, and outside any one Windows code page."""

SOURCE = """#include <cstdio>
int main(int count, char** arguments) { if (count > 1) { std::puts(arguments[1]); } }
"""
NAME = "пр oject ü 漢"


def test_directories_files_and_arguments_outside_ascii_work(ok, tmp_path):
    folder = tmp_path / NAME
    folder.mkdir()
    (folder / "прог.cpp").write_text(SOURCE)
    assert "аргумент ü 漢" in ok("run", "прог.cpp", "--", "аргумент ü 漢", cwd=folder)
    ok("init", "app", cwd=folder)
    ok("build", cwd=folder / "app")
    ok("run", cwd=folder / "app")
