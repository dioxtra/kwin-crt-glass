# CRT Glass: KWin efekti

Tüm ekranı ShaderGlass gibi bir CRT camının arkasından gösteren KDE Plasma (KWin) efekti.
OpenGL compositing ile çalışır. **KWin 6.8 veya üstü gerekir** (KWin 6.8.4'e karşı derlendi).
Plasma 6.8 öncesinin eklenti API'si farklı; eski sürümde derlemek gerekirse ayrıca uyarlanmalı.

Efektler: RGB fosfor slot-mask, tarama çizgileri, bombe (varsayılan hafif), yuvarlak tüp köşeleri,
bloom/parlama, cam yansıması, plastik çerçeve, vinyet, kenarlarda renk kayması, yeşil/amber monokrom,
kumlanma ve titreme.

## Kurulum

Eklenti senin makinende, senin KWin'ine karşı derlenir: KWin eklentileri yalnızca derlendikleri
KWin sürümüyle çalışır. **Plasma güncellemesinden sonra aynı komutla yeniden derle.**

```bash
git clone https://github.com/dioxtra/kwin-crt-glass.git
cd kwin-crt-glass
```

**Arch / CachyOS / EndeavourOS** (pacman paketi olarak, `pacman -R kwin-effect-crt-glass` ile kaldırılır):

```bash
cd packaging/arch && makepkg -si && crt-ayar ac
```

**Diğer dağıtımlar:**

```bash
bash install.sh --deps   # ilk sefer: derleme bağımlılıklarını da kurar (Fedora/openSUSE/Debian/Arch)
bash install.sh          # sonraki derlemeler
```

GitHub Actions her push'ta ve her pazartesi Arch'ın en yeni KWin'ine karşı derler; kırmızıya dönerse
yeni KWin API'yi değiştirmiş demektir. `v*` etiketi atınca derlenen dosyalar Releases'a konur.

## Kullanım

| Kısayol | İş |
|---|---|
| `Meta+Ctrl+C` | aç / kapat |
| `Meta+Ctrl+X` | sonraki preset |

Kısayolları Sistem Ayarları → Klavye → Kısayollar → KWin altından değiştirebilirsin.

```bash
crt-ayar               # kdialog ile preset seç
crt-ayar tv            # doğrudan preset
crt-ayar set Glare 0.8 # presetin üstüne tek bir değer yaz
crt-ayar reset         # yazılan değerleri sil
crt-ayar ac            # efekti etkinleştir / yeniden derledikten sonra yeniden yükle
crt-ayar kapat         # efekti devre dışı bırak
```

Efektin kendisi Sistem Ayarları → Masaüstü Efektleri listesinde "CRT Glass" olarak da görünür.

## Presetler

| Preset | Görünüm |
|---|---|
| `ince` | varsayılan; hafif bombe, ince ızgara, okunaklı |
| `arcade` | iri fosfor ızgarası ve tarama çizgileri (1. örnek görsel) |
| `tv` | çerçeve, cam yansıması, güçlü parlama (2. örnek görsel) |
| `retro` | `tv` ile aynı, üstüne kumlanma ve titreme |
| `yesil` / `amber` | tek renkli fosfor terminali |

## Ayarlar (`~/.config/kwinrc`, `[Effect-crt]`)

`Preset` seçilir, aşağıdaki anahtarlardan yazılanlar onu ezer.
En kolay yol: `preview/index.html` dosyasını tarayıcıda aç, kaydırıcılarla ayarla, alttaki metni kopyala.

| Anahtar | Aralık | Not |
|---|---|---|
| `Curvature` | 0–0.15 | bombe; 0 = düz |
| `CornerRadius` | px | tüp köşe yuvarlaklığı |
| `BezelSize` | px | çerçeve; görüntüyü küçültür (aşağıya bak) |
| `ScanlineStrength`, `ScanlineSize` | 0–1, px | |
| `MaskStrength`, `MaskSize` | 0–1, px | fosfor ızgarası; `MaskSize=2` iri ızgara |
| `BloomStrength`, `BloomRadius` | 0–1, px | parlama |
| `Glare` | 0–1 | cam yansıması |
| `Vignette`, `Brightness`, `Aberration` | | |
| `Monochrome`, `Tint` | 0–1, `r,g,b` | örn. `Tint=0.25,1,0.4` |
| `Noise`, `Flicker` | 0–0.3, 0–0.5 | 0'dan büyükse her kare yeniden çizilir (pil yer) |

Değişiklik sonrası: `qdbus6 org.kde.KWin /Effects reconfigureEffect crt` (crt-ayar bunu kendisi yapar).

## Bilinen sınırlar

- **Fare imleci ile görüntü kayması:** Bombe ve çerçeve görüntüyü kaydırır, tıklama ise gerçek konumda olur.
  Hafif bombede fark yalnızca köşelerde birkaç piksel. `BezelSize` büyüdükçe kenarlarda artar.
  Donanım imleci shader'dan geçmez; imlecin de bükülmesini istersen `/etc/environment` içine
  `KWIN_FORCE_SW_CURSOR=1` ekleyip oturumu yeniden başlat.
- Etkin olduğu sürece tam ekran oyunlarda direct scanout kapanır (biraz daha fazla GPU yükü).
- HDR çıkışta ara doku 8 bit olduğu için HDR aralığı kırpılır.
- KWin'in eklenti API'si Plasma 6 sürümleri arasında değişebiliyor. Derleme hata verirse hata çıktısını
  ve `kwin --version` çıktısını gönder, o sürüme uyarlarız.
