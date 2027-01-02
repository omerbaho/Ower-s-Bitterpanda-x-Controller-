# Ower's Bitterpanda x controller: PS5'te Xbox kolu, Bluetooth kulaklık, klavye, mouse ve direksiyon

**Türkçe** | [English](README.en.md) | [Web sitesi](https://omerbaho.github.io/Ower-s-Bitterpanda-x-Controller-/)

Jailbreak'li PS5'te Xbox, Switch, PS4, 8BitDo ve başka kolları **DualSense gibi** kullandıran, Bluetooth kulaklık, klavye, mouse ve direksiyon da bağlayan ücretsiz bir program (ELF payload). Kol, PS5'in kendi Bluetooth'una ya da USB'ye bağlanır. Oyun dosyalarını yamalamaya gerek yoktur.

<img src="docs/img/panel-tr.png" width="640" alt="Eşleştirme, bağlandı ve kulaklık ekranları">

*Gerçek arayüz; bilgisayarda, taklit cihazlarla alınmıştır.*

**Son sürüm: 0.6.0-panel56.** [Sürüm geçmişi ve eski sürümler](CHANGELOG.md). Kaynak kod açıktır (GPL-3.0).

Kol hoparlörü ve tetik düzeltmesi gerçek PS5'te Astro Bot ile denendi, Bluetooth kulaklık da gerçek PS5'te çalışıyor. panel56'nın kendisi ve diğer yeni özellikler yalnızca simülasyonla sınandı. Sorun çıkarırsa [panel27](versions/panel27/Owers-Bitterpanda-x-controller-panel27.elf) sürümüne dön.

## Nasıl çalışır?

<img src="docs/img/nasil-calisir.svg" width="560" alt="Kol, program, sanal DualSense ve PS5 arasındaki akış">

1. Program kolu Bluetooth ya da USB'den okur.
2. PS5'e sanal bir DualSense tanıtır ve tuşları ona aktarır.
3. Oyunun titreşimini kolun iki motoruna çevirir. PS5 oyunları titreşimi ses olarak gönderdiği için ince dokular aynı hissedilmez.

## Kurulum

1. [Programı indir](dist/Owers-Bitterpanda-x-controller.elf).
2. PS5'teki ELF yükleyicisine gönder (port 9021).
3. Medya bölümündeki simgeyi ya da aynı ağdaki bir tarayıcıda `http://PS5_IP:8095` adresini aç.
4. Kolu eşleştirme moduna al ya da USB'ye tak.
5. PS5 ekranında kullanıcını seç.

## Desteklenen kollar

Bluetooth: Xbox, DualShock 4, DualShock 3, DualSense, Switch ailesi, Wii, 8BitDo ve diğer HID kollar. USB: Xbox, DS4, DS3, Switch, Twin USB, PS2 adaptörleri ve birçok genel kol ya da 2.4 GHz alıcı.

Desteklenmeyen: Xbox 360 kablosuz alıcısı, Xbox One kablosuz adaptörü, USB'den Joy-Con.

## Klavye, fare ve direksiyon

<img src="docs/img/kediler.png" width="640" alt="İki kedi kulaklık, klavye, fare ve direksiyonla">

Hepsi panelden açılır, başlangıçta kapalıdır.

- **Klavye ve fare:** USB, Bluetooth ya da aynı ağdaki bir bilgisayar. Açık olan oyun tanınır ve PC sürümündeki tuşlar kendiliğinden yüklenir. 60'tan fazla hazır set vardır, seti olmayan oyun benzerininkini kullanır (Ghost of Yōtei, Ghost of Tsushima tuşlarıyla açılır).
- **Tuş kartı:** Telefondan paneli açınca oynadığın oyunun tuşları listelenir.
- **Tek tuşla birden çok tuş:** Örneğin klavyede V'ye basınca L3 ve R3 birlikte basılır.
- **Direksiyon (USB):** Logitech, Thrustmaster, Fanatec, Moza, Hori ve başka markalar. Bu programa bağlı bir kolla birlikte çalışır: gaza basınca sürüşe geçer, sol çubukla yürüyünce yayaya döner. [Model listesi](docs/DIREKSIYON.md).
- **GTA VI:** 1:1 fare ve araca binince değişen tuşlar. Oyunun belleğine yazar. Yalnızca tek kişilik oyunda kullan, çevrimiçi oyunda hesabın yasaklanabilir.

<p>
<img src="docs/img/panel40/kart-tr.png" width="32%" alt="Oyunun tuş kartı">
<img src="docs/img/panel40/birlesik-tr.png" width="32%" alt="Tek tuşla birden çok tuş">
<img src="docs/img/panel40/direksiyon-tr.png" width="32%" alt="Direksiyon">
</p>

<img src="docs/img/panel40/pc-tr.png" width="640" alt="Bilgisayardaki sayfa">

*Gerçek arayüz; bağlı cihazlar ve değerler örnektir.* **[Bütün ekran görüntüleri](docs/GORUNTULER.md)**

## Kulaklık

- **Bluetooth kulaklık:** Eşleştirme moduna al, panelde "Kulaklık ara"ya bas.
- **Kolla birlikte:** Önce kolu, sonra kulaklığı bağla. Ses çalarken kol bağlayacaksan önce panelde "DualSense'e yol ver"e bas.
- Kola takılan 3,5 mm kulaklık: DualShock 4'te kablolu ve Bluetooth, Xbox ve Switch 2 Pro'da yalnızca USB kablosuyla. Xbox kolu Bluetooth'ta ses taşımaz.
- PS5'in kendisinin çalmadığı USB kulaklıklar için deneme seçeneği.
- Bilinen sınır: DualSense Bluetooth'tayken PS5 oyunlarının titreşimi kulaklık sesini kesebilir. DualSense'i kabloyla kullan.
- Kulaklık şarjını bildiriyorsa yüzdesi panelde görünür.
- Kulaklık ve kol hoparlörü birlikte çalarken kısa kesintiler olabilir.
- Televizyonun sesi açık kalır, mikrofon çalışmaz, Bluetooth'ta ses biraz geç gelir.

<p>
<img src="docs/img/panel40/kulaklik-tr.png" width="32%" alt="Kulaklık">
<img src="docs/img/panel40/kulaklik-kol-tr.png" width="32%" alt="Kola takılan ve USB kulaklık">
</p>

## Kol hoparlörü, tetikler ve gyro

- **Kol hoparlörü (DualShock 4):** Oyunun DualSense hoparlörüne gönderdiği sesler koldan gelir. Panelde "Oyunun tüm sesi" de seçilebilir. Astro Bot'ta denendi, diğer oyunlar henüz denenmedi.
- **Astro Bot kurbağa eldivenleri:** Uyarlanabilir tetiği olmayan kollarla da yumruk atılır.
- **Gyro:** DualShock 4, DualSense, Switch Pro, Joy-Con ve başka kolların hareket sensörü PS5 oyunlarına aktarılır.

> **Uyarı:** Kol hoparlörü ve tetik düzeltmesi açık oyunun belleğini değiştirir. Çevrimiçi oynamadan önce panelde Hangi oyunlarda → **Yalnızca Astro**'yu seç ve oyunu yeniden başlat. Yoksa hesabın engellenebilir.

## Özellikler

- Titreşim ve güç ayarı
- Kol başına tuş atama
- **Ek tuşlar (M1, M2, arka tuşlar):** Her birine bir ya da birkaç PS5 tuşu ver, örneğin M1 = üçgen + kare. Xbox Elite 1 ve 2, DualSense Edge, Switch 2 Pro, Joy-Con SL/SR ile bazı 8BitDo, Flydigi ve GameSir kolları kendiliğinden tanınır. Diğerlerinde panelden **Ek tuş öğret**, Bluetooth'ta da çalışır.
- Panelde ve PS5 bildiriminde pil bilgisi (yalnızca pilini bildiren kollarda)

<p>
<img src="docs/img/panel40/tus-ayarlama-tr.png" width="32%" alt="Tuş atama">
<img src="docs/img/panel40/ek-tus-tr.png" width="32%" alt="Ek tuşlar">
</p>

*Ek tuşu öğretmek için: Tuş değiştir, Ek tuş öğret, kolu bırak, ek tuşa 3 kez bas. Ek tuş kolda başka bir tuşu taklit ediyorsa önce kolun kendi ayarından ona iki tuş ver (örneğin Select + L3).*

## Kol ekranı

**[Kol kol bağlanma adımları (görselli)](docs/BAGLANMA.md)**

<p>
<img src="docs/img/panel40/arama-tr.png" width="32%" alt="Bluetooth ile bağlanma">
<img src="docs/img/panel40/kol-tr.png" width="32%" alt="Kol bağlandı">
<img src="docs/img/panel40/kod-tr.png" width="32%" alt="Bluetooth klavye kodu">
</p>

*panel40, bilgisayarda taklit cihazlarla alındı. Pil değeri ve kod örnektir.*

## Ne denendi?

**Gerçek PS5'te (yazılım 14.42) çalışıyor: Xbox, Nintendo Switch, PlayStation 4 kolları ve DualSense.**

Xbox ve PS4 kolunda Bluetooth titreşimi de doğrulandı. Xbox kollarında pil yüzdesi görünüyor, doğruluğu henüz kontrol edilmedi. Diğer kollar, ek tuşlar, klavye, fare, direksiyon ve GTA VI kısmı yalnızca bilgisayardaki simülasyonla sınandı, gerçek cihazda denenmedi. Sorun görürsen Issues bölümüne yaz.

## Sık sorulanlar

### PS5'te Xbox kolu nasıl kullanılır?

Jailbreak'li PS5'te bu programla doğrudan Bluetooth'tan ya da USB kablosuyla bağlanır. Programı ELF yükleyicisine gönder, panelde Xbox'ı seç, kolu eşleştirme moduna al. PS5 onu DualSense olarak görür, oyunlarda titreşim de çalışır. Jailbreak'siz PS5'te bu program çalışmaz, orada ayrı bir USB dönüştürücü gerekir.

### PS5'e Bluetooth kulaklık nasıl bağlanır?

PS5 normalde Bluetooth kulaklık desteklemez. Jailbreak'li PS5'te bu programın panelinden "Kulaklık ara" ile bağlanır, AirPods dahil standart Bluetooth ses (A2DP, SBC) kullanan kulaklıklar hedeflenir. Bu özellik panel34 ile geldi, gerçek PS5'te denendi.

### PS5'te Switch, PS4 ya da 8BitDo kolu çalışır mı?

Jailbreak'li PS5'te evet. Nintendo Switch ve PS4 (DualShock 4) kolları gerçek PS5'te denendi. 8BitDo, DualShock 3, Wii ve diğer kollar yalnızca simülasyonla sınandı.

### PS5'te klavye, mouse ve direksiyon kullanılır mı?

Bu programla USB ve Bluetooth klavye ile mouse, USB direksiyon DualSense gibi görünür, böylece klavye desteği olmayan oyunlarda da kullanılabilir. Gerçek cihazda henüz denenmedi.

### Hangi PS5 yazılımı gerekir?

ELF yükleyicisi çalışan jailbreak'li bir PS5. 14.42'de denendi.

## Derleme

[ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk) gerekir.

```bash
export PS5_PAYLOAD_SDK=/path/to/sdk
make
```

## Destek ol

Program ücretsizdir, destek tamamen isteğe bağlıdır. [Kreosus sayfamdan destek olabilirsin](https://kreosus.com/bos7873228) ya da QR kodunu telefonunla okut.

<a href="https://kreosus.com/bos7873228"><img src="docs/img/kreosus-qr.png" width="220" alt="Kreosus destek sayfası QR kodu"></a>

Yurt dışından destek için [Buy Me a Coffee sayfam](https://buymeacoffee.com/omerbaho):

<a href="https://buymeacoffee.com/omerbaho"><img src="docs/img/buymeacoffee-qr.png" width="220" alt="Buy Me a Coffee sayfası QR kodu"></a>

## Teşekkür ve lisans

[AnyController](https://github.com/wouhliss/AnyController) projesinden uyarlanmıştır ([özgün belgesi](docs/ANYCONTROLLER.md)). PS5 titreşim çevirisi [octet](https://github.com/sub0x00001/octet) değişikliğine ve cemitoc'un OmniPad CE çalışmasına dayanır. Klavye, fare ve direksiyonun temeli coru182'nin [PS5 Control Hub](https://github.com/coru182/PS5-Control-Hub), GTA VI kısmı soldsawn'ın [ps5-gta6-rawaim](https://github.com/soldsawn/ps5-gta6-rawaim) projesidir. Diğer kaynaklar: [Bluetooth](src/bluetooth/NOTICE.md), [klavye ve fare](src/hub/NOTICE.md), [direksiyon](src/controllers/NOTICE.md).

GPL-3.0, bkz. [LICENSE](LICENSE). Sony, Nintendo veya Microsoft ile bağlantılı değildir.
