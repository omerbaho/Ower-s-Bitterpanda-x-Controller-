# Sürüm geçmişi

[English below](#version-history)

Her sürüm numarası `0.6.0-panelN` biçimindedir. Yalnızca elimde hem derlemesi hem kaynağı bulunan sürümler dosya olarak yayımlandı. Diğer ara sürümler aşağıda not olarak geçiyor.

| Sürüm | Derleme | Kaynak kod |
|---|---|---|
| panel57 (yayımlanmadı) | henüz yok | henüz yok |
| panel56 | [ELF](versions/panel56/Owers-Bitterpanda-x-controller-panel56.elf) | [kaynak](versions/panel56/source-panel56.tar.gz) |
| panel41 | [ELF](versions/panel41/Owers-Bitterpanda-x-controller-panel41.elf) | [kaynak](versions/panel41/source-panel41.tar.gz) |
| panel40 | [ELF](versions/panel40/Owers-Bitterpanda-x-controller-panel40.elf) | [kaynak](versions/panel40/source-panel40.tar.gz) |
| panel39 | [ELF](versions/panel39/Owers-Bitterpanda-x-controller-panel39.elf) | [kaynak](versions/panel39/source-panel39.tar.gz) |
| panel37 | [ELF](versions/panel37/Owers-Bitterpanda-x-controller-panel37.elf) | [kaynak](versions/panel37/source-panel37.tar.gz) |
| panel35 | [ELF](versions/panel35/Owers-Bitterpanda-x-controller-panel35.elf) | [kaynak](versions/panel35/source-panel35.tar.gz) |
| panel34 | [ELF](versions/panel34/Owers-Bitterpanda-x-controller-panel34.elf) | [kaynak](versions/panel34/source-panel34.tar.gz) |
| panel33 | [ELF](versions/panel33/Owers-Bitterpanda-x-controller-panel33.elf) | [kaynak](versions/panel33/source-panel33.tar.gz) |
| panel32 | [ELF](versions/panel32/Owers-Bitterpanda-x-controller-panel32.elf) | [kaynak](versions/panel32/source-panel32.tar.gz) |
| panel31 | [ELF](versions/panel31/Owers-Bitterpanda-x-controller-panel31.elf) | [kaynak](versions/panel31/source-panel31.tar.gz) |
| panel30 | [ELF](versions/panel30/Owers-Bitterpanda-x-controller-panel30.elf) | [kaynak](versions/panel30/source-panel30.tar.gz) |
| panel29 | [ELF](versions/panel29/Owers-Bitterpanda-x-controller-panel29.elf) | [kaynak](versions/panel29/source-panel29.tar.gz) |
| panel28 (tanı sürümü) | [ELF](versions/panel28/Owers-Bitterpanda-x-controller-panel28-tani.elf) | [kaynak](versions/panel28/source-panel28.tar.gz) |
| panel27 | [ELF](versions/panel27/Owers-Bitterpanda-x-controller-panel27.elf) | [kaynak](https://github.com/omerbaho/ower-s-bitterpanda-x-controller-/tree/v0.6.0-panel27) |
| panel13 | [ELF](versions/panel13/Owers-Bitterpanda-x-controller-panel13.elf) | [kaynak](versions/panel13/source-panel13.tar.gz) |
| panel8 | [ELF](versions/panel8/Owers-Bitterpanda-x-controller-panel8.elf) | [kaynak](versions/panel8/source-panel8.tar.gz) |
| panel6 | [ELF](versions/panel6/Owers-Bitterpanda-x-controller-panel6.elf) | [kaynak](versions/panel6/source-panel6.tar.gz) |

Kaynak arşivi olan sürümler derlendiğinde yukarıdaki ELF dosyaları bayt bayt aynı çıkar.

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

## panel28 (tanı sürümü)
- panel27 ile aynı. Yalnızca USB kolların gönderdiği veriyi teknik kayda yazar. Tuşları yanlış çalışan bir 2.4 GHz kol için yapıldı.

## panel29
- USB klavye ve fare. Temeli coru182'nin PS5 Control Hub projesi.
- Direksiyon: Logitech G29 ve G923, Thrustmaster T300 RS ve T-GT II, Hori Racing Wheel Apex.

## panel30
- Control Hub'daki düzeltmeler: F6 duraklatır, F8 yeniden bağlar, Create ile Options direksiyonu duraklatır.
- PS5 klavyeyi ya da fareyi geri alırsa program yeniden devralır.

## panel31
- Oyuna göre tuşlar: yaklaşık 50 oyun için hazır, panelden değiştirilebilir.
- Aynı ağdaki bilgisayarın klavyesi ve faresi (`/play` sayfası).
- GTA VI'da 1:1 fare ve araca binince değişen tuşlar. Temeli soldsawn'ın ps5-gta6-rawaim projesi.

## panel32
- GTA VI kısmı oyunun 01.002.001, 01.002.002 ve 01.003.001 sürümlerini tanır.

## panel33
- Bluetooth klavye ve fare. Kod isteyen klavyelerde kod ekranda ve panelde çıkar.
- Direksiyon bütün oyunlarda kolla birlikte çalışır, sürüşü gaz pedalından ya da direksiyonun dönmesinden anlar.
- Daha çok direksiyon: Logitech G25, G27, G920, G923 (Xbox), Driving Force serisi, MOMO, PRO; Thrustmaster T150, TMX, T248, TX, T500, TS serisi; Fanatec; Moza, Simagic, PXN ve başkaları.
- Tanınmayan direksiyonun pedalları ve tuşları panelden öğretilebilir.
- Panelde direksiyonun açısı ve pedalları canlı görünür.

## panel34
- Bluetooth kulaklık: oyunun sesi kulaklığa gider. Televizyonun sesi açık kalır, mikrofon çalışmaz, ses biraz geç gelir.
- Kola takılan 3,5 mm kulaklık: DualShock 4'te kablolu ve Bluetooth, Xbox ve Switch 2 Pro'da yalnızca USB kablosuyla. Xbox kolu Bluetooth'ta ses taşımaz.
- PS5'in kendisinin çalmadığı USB kulaklıklar için deneme seçeneği.
- Bilinen sınır: DualSense Bluetooth'tayken PS5 oyunlarının titreşimi kulaklık sesini kesebilir. DualSense'i kabloyla kullan.

## panel35
- Düzeltme: kulaklık açıkken oyun sesi alınamazsa program kendi yetkisini kalıcı değiştiriyordu, bu PS4 oyunlarının titreşimini bozabilirdi. Artık yetkiyi geri veriyor.
- Panelde iki kedi kulaklık, klavye, fare ve direksiyonla.

## panel36 – panel37 (panel36 ayrı dosya değil)
- Açık olan oyun tanınır, PC sürümündeki tuşlar kendiliğinden yüklenir. Seti olmayan oyun benzerininkini kullanır (Ghost of Yōtei, Ghost of Tsushima tuşlarıyla açılır).
- Oyunun tuş kartı: telefondan paneli açınca hangi tuşun ne yaptığı görünür.
- Her oyunun tuşları ayrı değiştirilebilir ve kaydedilir.
- Tek tuşla birden çok tuş: örneğin klavyede V, L3 ve R3'e birlikte basar.

## panel38 – panel39 (panel38 ayrı dosya değil)
- Ek tuşlar (M1, M2, arka tuşlar): her birine bir ya da birkaç PS5 tuşu verilir, örneğin M1 = üçgen + kare. Xbox Elite 1 ve 2, DualSense Edge, Switch 2 Pro, Joy-Con SL/SR ile bazı 8BitDo, Flydigi ve GameSir kolları tanınır.
- Ek tuş öğret: tanınmayan kolların ek tuşları panelden öğretilir, Bluetooth'ta da çalışır.

## panel40
- Düzeltme: bir kulaklık ya da kol bağlanırken kapanırsa program olmayan bağlantıyı bekleyip bütün Bluetooth cihazlarını engelleyebiliyordu.
- Düzeltme: yeniden eşleşen kulaklık kol diye kaydedilip bir daha çalışmayabiliyordu.

## panel41
- Bluetooth kulaklık bağlıyken DualSense ya da DualShock 4'ün bağlanamaması ve kopması için düzeltme: bağlı kol yokken kulaklığın sesi 20 saniye bekler, kol o arada bağlanır. Kol bağlıyken kulaklık Bluetooth'u daha az meşgul eder.
- Ses çalarken sonradan kol bağlamak için önce panelde **DualSense'e yol ver**'e bas.

### Ne denendi?

## panel57 (yayımlanmadı, deneme)
- **Düzeltme (gerçek PS5'te denenmedi):** Bluetooth kulaklık ve kol hoparlörü birlikte çalarken olan kısa ses kesintileri için. Kol hoparlörü de çalarken program, gönderildiği bildirilmeyen ses paketini 60 ms yerine 30 ms sonra gitmiş sayıyordu. Kulaklığın kendi hesabı 60 ms'de kalmıştı; bu yüzden ses geride kalıp ileri atlıyordu. Artık kulaklık da kol hoparlörü çalarken 30 ms sayıyor.
- Kesinti sürerse ya da başka sorun çıkarsa panel56'ya dön.

## panel56
- **Kol hoparlörü:** Oyunun DualSense hoparlörüne gönderdiği sesler DualShock 4'ün hoparlöründen gelir. İstersen oyunun bütün sesini de verir. Gerçek PS5'te Astro Bot'ta denendi. Diğer oyunlar henüz denenmedi.
- **Astro Bot kurbağa eldivenleri:** DualSense olmayan kollarda çıkmayan yumruk artık çıkıyor (gerçek PS5'te denendi).
- **Hareket sensörü (gyro):** DualShock 4, DualSense, Switch Pro, Joy-Con, Switch 2 (Bluetooth), DualShock 3 (yalnızca dönüş) ile bazı Flydigi ve GameSir kolları.
- **Bluetooth kulaklığın şarjı** panelde görünür (şarjını bildiren kulaklıklarda).
- Kulaklık eşleşmesi takılırsa yaklaşık 5 saniye sonra yeniden denenir.
- Bilinen sorun: kulaklık ve kol hoparlörü birlikte çalarken seste kısa kesintiler olabilir.

> **Uyarı:** Kol hoparlörü ve tetik düzeltmesi açık oyunun belleğini değiştirir. Çevrimiçi oynamadan önce panelde Kol hoparlörü → Hangi oyunlarda → **Yalnızca Astro**'yu seç ve oyunu yeniden başlat. Yoksa hesabın engellenebilir.

Gerçek PS5'te (14.42) Xbox, Nintendo Switch, PS4 kolları ve DualSense çalışıyor. Xbox ve PS4'te Bluetooth titreşimi doğrulandı; Xbox'ta pil yüzdesi görünüyor (doğruluğu kontrol edilmedi). panel41'de Bluetooth kulaklık kollarla birlikte kısa süre denendi, sorun görülmedi. Diğer kollar, özelliklerin çoğu ve panel28'den sonra eklenenler yalnızca simülasyonla sınandı.

---

# Version history

Builds are numbered `0.6.0-panelN`. Files are published only for versions whose build and source were both kept (table above). Every version with a source archive rebuilds byte for byte; panel27's source is the repository at tag v0.6.0-panel27.

- **panel6:** web panel on port 8095, Media tile, cat stickers, Bluetooth controllers, on top of AnyController 0.6.0.
- **panel8:** PS5 haptics translated to motors; vibration from game sound; "make way for the DualSense" button.
- **panel13:** USB vibration, Twin USB, strength setting, controller shapes and animations.
- **14:** vibration extended to USB pads and dongles. **15:** unknown pads try the Xbox rumble command. **16:** PS2 USB adapters. **17–18:** button remapping with each pad's own button names. **19:** Wii Remote vibration. **20:** battery/charging display fixed. **21–22:** PS5 battery notifications. **23:** Switch battery fixes. **24–25:** Xbox battery over USB, low warning fix. **26:** name and battery icon at the top of the panel.
- **panel27:** reads the Bluetooth Battery Service of Xbox Series pads.
- **panel28 (diagnostic):** the same as panel27, but logs what a USB pad sends.
- **panel29:** USB keyboard and mouse, and racing wheels (Logitech G29/G923, Thrustmaster T300 RS/T-GT II, Hori Apex), based on coru182's PS5 Control Hub.
- **panel30:** Control Hub's fixes: F6 pauses, F8 reconnects, Create + Options pauses a wheel, devices are taken back if the PS5 grabs them again.
- **panel31:** keys for each of about 50 games, editable in the panel; a computer's keyboard and mouse over the network (`/play`); GTA VI 1:1 mouse and vehicle keys, based on soldsawn's ps5-gta6-rawaim.
- **panel32:** the GTA VI part knows versions 01.002.001, 01.002.002 and 01.003.001.
- **panel33:** Bluetooth keyboards and mice, with a code on the screen for keyboards that want one; a wheel plays along with a controller in every game and notices driving by itself; many more wheels; pedals and buttons of an unknown wheel can be taught; the wheel's angle and pedals are shown live.
- **panel34:** Bluetooth headphones; 3.5 mm headphones in a controller (DualShock 4 by cable and Bluetooth, Xbox and Switch 2 Pro by cable only); an option for USB headphones.
- **panel35:** capturing sound for headphones no longer changes the program's rights for good, which could break vibration in PS4 games; new cat drawings.
- **panel36–37:** the running game is recognised and the keys of its PC version load by themselves, borrowed from a similar game where there is no set; a key card for the phone; each game's keys are kept on their own; one key for several buttons.
- **panel38–39:** extra buttons (M1, M2, paddles) that press one or several PS5 buttons; buttons of unknown controllers can be taught, over Bluetooth too.
- **panel40:** two Bluetooth fixes: a device switched off while connecting could block all others, and headphones paired again could be saved as a controller.
- **panel41:** Fix for a DualSense or DualShock 4 that could not connect, or dropped, next to Bluetooth headphones: with no controller connected the sound waits 20 seconds so that one can. While controllers are connected, headphones take less of the Bluetooth air.
- **panel56:** Controller speaker on the DualShock 4 with the sounds a game sends to the DualSense; Astro Bot's frog gloves work with other controllers; motion sensors for the DualShock 4, DualSense, Switch and others; battery of Bluetooth headphones. Choose Astro only in the panel before playing online.
- **panel57 (unreleased, experimental):** Fix for short breaks in the sound while Bluetooth headphones and the controller speaker play together: with the speaker playing, a packet the chip does not report as sent now counts as sent after 30 ms for the headphones too, not 60 ms. Not tested on a real PS5.

**Tested on a real PS5 (14.42):** Xbox, Nintendo Switch, PS4 and DualSense controllers work. Bluetooth vibration confirmed for Xbox and PS4; Xbox pads show a battery percentage (accuracy not checked). In panel41, Bluetooth headphones next to controllers were tried for a short time without trouble. Other controllers, most features, and everything added after panel28 were only simulated.
