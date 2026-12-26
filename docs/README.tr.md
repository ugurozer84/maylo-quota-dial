# Maylo Quota Dial

**Yapay zekâ kullanım kotanı tek bakışta gör.**

Gemini, Claude, OpenAI kotaları ve isteğe bağlı sunucu sağlığı için ücretsiz, açık kaynak, salt okunur bir gösterge. ESP32 donanımıyla ya da yerel ağdaki parola korumalı tarayıcı paneliyle kullanılabilir.

[Tarayıcı demosunu aç](https://ugurozer84.github.io/maylo-quota-dial/?lang=tr) · [English](../README.md) · [JSON veri sözleşmesi](protocol.md)

![Projeden üretilen yuvarlak ekran önizlemesi](faces.png)

*Bu görsel simülasyondan üretilmiştir; fiziksel cihaz fotoğrafı değildir.*

Demo cihaz, hesap, API anahtarı veya ücretli model çağrısı istemez. Tamamen tarayıcıda çalışır ve yalnızca örnek veri kullanır. Gerçek kotayı göstermek için ayrıca yetkili bir veri aktarıcı gerekir. Cihazdaki yazılımı değiştirmeden deneyebilirsin. Yerelde `docs/index.html` dosyasını açmak da yeterli.

## Desteklenen kartlar

- **DFRobot DFR1221 (ESP32-S3):** animasyonlu yuvarlak dokunmatik ekran ve beş Wi-Fi profili. Aşağı kaydırıp **Wi-Fi**'ye dokununca kayıtlı ağları seçebilirsin; **Search** yakındaki ağları listeler; ekrandaki klavyeyle yedek profil ekleyebilirsin. Ana ağ ve relay için **Phone setup** veya 10 saniye basılı tutma ile geçici portalı aç. Portal parolası cihaz başına üretilir, kayıtlı kalır ve ekranda gösterilir. Sunucu sağlığı, açıksa, AI özetinden hemen önce gelir. Özet en az iki AI sağlayıcısı açıkken görünür. Sunucu sayfasına dokununca ayrıntılar kayarak açılır; yönetim kutuları yalnızca önizlemedir. **Refresh Stats** salt okunur güncelleme isteği gönderir.
- **Genel ESP32:** [taşınabilir örnek](../examples/MayloQuotaPortable/MayloQuotaPortable.ino) kartın IP adresi üzerinden parola korumalı yerel panel sunar. Ekran gerekmez. Örnek SPI ILI9341 profili ayrıca fiziksel LCD'ye çizebilir; başka ekranlar için pin ve sürücü uyarlaması gerekir. ESP8266 desteklenmez.
- **Ses:** sadece [isteğe bağlı DFR1221 derlemesinde](../voice/README.md) bulunur ve varsayılan kapalıdır. Ses cihazda işlenir.

```sh
python3 relay/setup_local.py --init
python3 relay/quota_relay.py --demo
```

Gerçek veri için `--demo` olmadan başlat ve yetkili bir dışa aktarıcıyla [örnek JSON](../relay/readings.example.json) biçiminde veri yaz. Anahtar ve Wi-Fi parolaları repoya girmez. Yerel HTTP servisini sadece güvenilir ağda kullan, internete açma. İsteğe bağlı uzak HTTPS relay için [örnek başlığı](../MayloQuotaDial/LocalRemote.example.h) Git dışında tutulan `LocalRemote.h` dosyasına kopyala; kendi HTTPS adresini, ayrı relay anahtarını ve CA sertifikanı gir. Varsayılan derlemede uzak adres yoktur. Genel ESP32'yi hazırlamak için `python3 relay/setup_local.py --portable PORT` kullan. [Kurulum, derleme ve bağlantı bilgileri](../README.md).
