"""Derlenmiş programı baştan sona dener: Türkçe metin, çok satırlı komut, hata kodu, kalıcılık."""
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
    code, out, err = run("\ufeffCREATE TABLE o (id INTEGER PRIMARY KEY, ad TEXT);\r\n"
                         "INSERT INTO o VALUES (1,'Ayşe'),\n (2,'İğdır; ''x''');", db)
    assert (code, out, err) == (0, "Tamam\n2 satır etkilendi\n", ""), (code, out, err)

    code, out, _ = run("SELECT * FROM o;\n.check\n", db)
    assert (code, out) == (0, "id | ad\n1 | Ayşe\n2 | İğdır; 'x'\nVeritabanı sağlam\n"), out

    # Hatadan sonra betik durur, açık işlem geri alınır.
    code, _, err = run("BEGIN; DELETE FROM o; HATA; DELETE FROM o;", db)
    assert code == 1 and "geri alındı" in err, err
    assert run("SELECT COUNT(*) FROM o;", db)[1] == "count(*)\n2\n"

    # COMMIT edilmeden kapanan işlem kaybolur.
    assert run("BEGIN; DELETE FROM o;", db)[0] == 0
    assert run("SELECT COUNT(*) FROM o;", db)[1] == "count(*)\n2\n"

    assert run("SELECT 1", db)[0] == 1  # noktalı virgül yok
    other = pathlib.Path(folder) / "not.txt"
    other.write_text("merhaba")
    assert run("", other)[0] == 1 and other.read_text() == "merhaba"
print("kabuk testleri geçti")
