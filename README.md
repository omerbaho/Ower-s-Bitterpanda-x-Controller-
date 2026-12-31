# Ower's Bitterpanda x controller

**Türkçe** | [English](README.en.md)

Jailbreak'li PS5'te başka marka kolları **DualSense gibi** kullandıran bir program (ELF payload). Kol, PS5'in kendi Bluetooth'una ya da USB'ye bağlanır. Oyunları yamalamaya gerek yoktur.

<img src="docs/img/panel-tr.png" width="640" alt="Eşleştirme ve bağlandı ekranları">

*Gerçek arayüz; bilgisayarda, taklit bir kolla alınmıştır.*

**İndirilen sürüm: 0.6.0-panel6.** Depodaki kaynak kod daha yeni bir sürüme aittir ve bu ELF'i birebir üretmez.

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

Bluetooth: Xbox, DualShock 4, DualShock 3, Switch ailesi, 8BitDo ve diğer HID kollar. Bu sürümde USB'den bağlanan kollarda titreşim, Twin USB desteği ve titreşim güç ayarı yoktur.

## Ne denendi?

Proje gerçek PS5'te (yazılım 14.42) Xbox koluyla denendi, ancak bu dosyanın kendisi için ayrı bir test kaydı yok. Diğer kolların çoğu denenmedi. Sorun görürsen Issues bölümüne yaz.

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

[AnyController](https://github.com/wouhliss/AnyController) projesinden uyarlanmıştır ([özgün belgesi](docs/ANYCONTROLLER.md)). PS5 titreşim çevirisi [octet](https://github.com/sub0x00001/octet) değişikliğine ve cemitoc'un OmniPad CE çalışmasına dayanır. Diğer kaynaklar [NOTICE](src/bluetooth/NOTICE.md) dosyasındadır.

GPL-3.0, bkz. [LICENSE](LICENSE). Sony, Nintendo veya Microsoft ile bağlantılı değildir.
