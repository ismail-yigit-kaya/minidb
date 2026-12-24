"""End-to-end test of the built program: non-ASCII text, multi-line statements, exit codes, persistence."""
import pathlib
import subprocess
import sys
import tempfile

program = str(pathlib.Path(sys.argv[1]).resolve())


def run(sql, *args):
    p = subprocess.run([program, *map(str, args)], input=sql.encode("utf-8"), capture_output=True, timeout=30)
    return p.returncode, p.stdout.decode("utf-8").replace("\r\n", "\n"), p.stderr.decode("utf-8")


with tempfile.TemporaryDirectory() as folder:
    db = pathlib.Path(folder) / "öğrenci İ.db"
    code, out, err = run("\ufeffCREATE TABLE o (id INTEGER PRIMARY KEY, name TEXT);\r\n"
                         "INSERT INTO o VALUES (1,'Ayşe'),\n (2,'İğdır; ''x''');", db)
    assert (code, out, err) == (0, "OK\n2 row(s) affected\n", ""), (code, out, err)

    code, out, _ = run("SELECT * FROM o;\n.check\n", db)
    assert (code, out) == (0, "id | name\n1 | Ayşe\n2 | İğdır; 'x'\nDatabase is intact\n"), out

    # A script stops at the first error and the open transaction is rolled back.
    code, _, err = run("BEGIN; DELETE FROM o; BOGUS; DELETE FROM o;", db)
    assert code == 1 and "rolled back" in err, err
    assert run("SELECT COUNT(*) FROM o;", db)[1] == "count(*)\n2\n"

    # A transaction that ends without COMMIT is lost.
    assert run("BEGIN; DELETE FROM o;", db)[0] == 0
    assert run("SELECT COUNT(*) FROM o;", db)[1] == "count(*)\n2\n"

    assert run("SELECT 1", db)[0] == 1  # no semicolon
    other = pathlib.Path(folder) / "note.txt"
    other.write_text("hello")
    assert run("", other)[0] == 1 and other.read_text() == "hello"
print("shell tests passed")
