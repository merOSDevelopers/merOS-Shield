# Yerlesim karsilastirma duzenegi (Chrome <-> MerEngine)

Linux gelistirme araci (Windows derlemesine girmez). Ayni HTML sayfasini Chrome (Playwright, JS kapali) ve
MerEngine'de ayni yazi tipleriyle (Liberation) yerlestirir, her elemanin kutusunu DOM yoluyla eslestirir.

- `layout_dump.cpp`: HTML -> DOM -> CSS -> stil -> yerlesim; kutulari ve cizim listesini JSON olarak doker
  (FreeType ile metin olcumu; resim boyutlari dosya basligindan).
- `diff.py sayfa.html [--png onek]`: tek sayfa; "kok" hatalari (ebeveyni dogru, kendisi sapan kutular) listeler,
  `--png` ile iki cizimi kaydeder.
- `batch.py liste.txt`: toplu puanlama.

Derleme: `g++ -std=c++17 -DMEROS_ANDROID -DNOMINMAX -Isrc -Iandroid/jni/shim -Iandroid/jni -I/usr/include/freetype2
src/{css,dom,html,layout,style,url,svg}.cpp tests/layoutdiff/layout_dump.cpp -lfreetype -o layout_dump`
