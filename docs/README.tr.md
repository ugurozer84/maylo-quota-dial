# Maylo Quota Dial

Gemini, Claude, OpenAI kotaları ve isteğe bağlı sunucu sağlığı için salt okunur ekran. [Standart JSON veri sözleşmesi](protocol.md) sayesinde özel bir ajan, servis ya da API anahtarı gerekmez. Demo gerçek kota göstermez.

- **DFRobot DFR1221 (ESP32-S3):** animasyonlu yuvarlak dokunmatik ekran ve beş Wi-Fi profili. Aşağı kaydırıp **Wi-Fi**'ye dokununca kayıtlı ağları seçebilirsin; portal yalnızca **Add / Edit Network** veya 10 saniye basılı tutmayla açılır. Sunucu sağlığı, açıksa, AI özetinden hemen önce gelir. Özet en az iki AI sağlayıcısı açıkken görünür. Ekranda sunucuyu yöneten komut yoktur.
- **Genel ESP32:** [taşınabilir örnek](../examples/MayloQuotaPortable/MayloQuotaPortable.ino) kartın IP adresi üzerinden parola korumalı yerel panel sunar. Ekran gerekmez. Örnek SPI ILI9341 profili ayrıca fiziksel LCD'ye çizebilir; başka ekranlar için pin ve sürücü uyarlaması gerekir. ESP8266 desteklenmez.
- **Ses:** sadece [isteğe bağlı DFR1221 derlemesinde](../voice/README.md) bulunur ve varsayılan kapalıdır. Ses cihazda işlenir.

```sh
python3 relay/setup_local.py --init
python3 relay/quota_relay.py --demo
```

Gerçek veri için `--demo` olmadan başlat ve yetkili bir dışa aktarıcıyla [örnek JSON](../relay/readings.example.json) biçiminde veri yaz. Anahtar ve Wi-Fi parolaları repoya girmez. Yerel HTTP servisini sadece güvenilir ağda kullan, internete açma. Genel ESP32'yi hazırlamak için `python3 relay/setup_local.py --portable PORT` kullan. [Kurulum, derleme ve bağlantı bilgileri](../README.md).
