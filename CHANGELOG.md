# Sürüm geçmişi

[English below](#version-history)

Her sürüm numarası `0.6.0-panelN` biçimindedir. Yalnızca elimde hem derlemesi hem kaynağı bulunan sürümler dosya olarak yayımlandı. Diğer ara sürümler aşağıda not olarak geçiyor.

| Sürüm | Derleme | Kaynak kod |
|---|---|---|
| panel27 (son) | [ELF](versions/panel27/Owers-Bitterpanda-x-controller-panel27.elf) | deponun kendisi |
| panel13 | [ELF](versions/panel13/Owers-Bitterpanda-x-controller-panel13.elf) | [kaynak](versions/panel13/source-panel13.tar.gz) |
| panel8 | [ELF](versions/panel8/Owers-Bitterpanda-x-controller-panel8.elf) | [kaynak](versions/panel8/source-panel8.tar.gz) |
| panel6 | [ELF](versions/panel6/Owers-Bitterpanda-x-controller-panel6.elf) | [kaynak](versions/panel6/source-panel6.tar.gz) |

panel6, panel8 ve panel13 kaynaklarından derlendiğinde yukarıdaki ELF dosyaları bayt bayt aynı çıkar.

## panel6
AnyController 0.6.0 üzerine: web paneli (port 8095), PS5 Medya bölümünde simge, kedi çıkartmaları, Bluetooth kollar.

## panel8 (panel6'dan sonra)
- PS5 oyunlarının haptik titreşimi kolun motorlarına çevriliyor.
- Kendi titreşimi olmayan oyunlarda oyunun sesinden titreşim üretiliyor.
- DualSense bağlanamazsa panelden "yol ver" düğmesi.

## panel13 (panel8'den sonra)
- USB kollarda titreşim ve Twin USB desteği.
- Titreşim güç ayarı.
- Panelde kol şekilleri ve bağlanma animasyonları.

## panel14 – panel26 (ayrı dosya yok)
- **14:** Titreşim, USB ve alıcıyla bağlanan kollara genişletildi.
- **15:** Tanınmayan kollarda titreşim, Xbox komutuyla deneniyor.
- **16:** PS2 kolu USB adaptörleri.
- **17:** Kol başına tuş atama menüsü.
- **18:** Menüde kolun kendi tuş adları.
- **19:** Wii Remote titreşimi.
- **20:** Pil ve şarj bilgisinin doğru gösterilmesi.
- **21–22:** PS5 pil bildirimleri.
- **23:** Switch kollarında pil yüzdesi düzeltmeleri.
- **24:** USB'de Xbox pil bilgisi.
- **25:** Xbox az pil uyarısı düzeltmesi.
- **26:** Panelin üstünde kol adı, pil simgesi ve yüzde.

## panel27
- Xbox Series kollarında Bluetooth pil servisi okunuyor.

### Ne denendi?
Gerçek PS5'te (14.42) Xbox, Nintendo Switch, PS4 kolları ve DualSense çalışıyor. Xbox ve PS4'te Bluetooth titreşimi doğrulandı; Xbox'ta pil yüzdesi görünüyor (doğruluğu kontrol edilmedi). Diğer kollar ve özelliklerin çoğu yalnızca simülasyonla sınandı.

---

# Version history

Builds are numbered `0.6.0-panelN`. Files are published only for versions whose build and source were both kept (table above). panel6, panel8 and panel13 rebuild byte for byte from their source archives; panel27's source is this repository.

- **panel6:** web panel on port 8095, Media tile, cat stickers, Bluetooth controllers, on top of AnyController 0.6.0.
- **panel8:** PS5 haptics translated to motors; vibration from game sound; "make way for the DualSense" button.
- **panel13:** USB vibration, Twin USB, strength setting, controller shapes and animations.
- **14:** vibration extended to USB pads and dongles. **15:** unknown pads try the Xbox rumble command. **16:** PS2 USB adapters. **17–18:** button remapping with each pad's own button names. **19:** Wii Remote vibration. **20:** battery/charging display fixed. **21–22:** PS5 battery notifications. **23:** Switch battery fixes. **24–25:** Xbox battery over USB, low warning fix. **26:** name and battery icon at the top of the panel.
- **panel27:** reads the Bluetooth Battery Service of Xbox Series pads.

**Tested on a real PS5 (14.42):** Xbox, Nintendo Switch, PS4 and DualSense controllers work. Bluetooth vibration confirmed for Xbox and PS4; Xbox pads show a battery percentage (accuracy not checked). Other controllers and most features were only simulated.
