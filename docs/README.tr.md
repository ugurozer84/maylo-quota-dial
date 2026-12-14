# Maylo Kota Kadranı

**DFRobot DFR1221** için bağımsız, yuvarlak bir kota ekranı. Gemini, Claude ve OpenAI/Codex yüzlerinden istediklerinizi seçin. Özet yalnızca en az iki sağlayıcı seçiliyse görünür.

- **Dokunma veya sola kaydırma:** Sonraki yüz. **Sağa kaydırma:** Önceki yüz.
- **3 saniye basılı tutup bırakma:** Otomatik geçişi durdur veya sürdür. Kilitliyken de dokunarak ya da kaydırarak yüz değiştirilebilir; otomatik geçiş duraklatılmış kalır.
- **10 saniye kesintisiz basma:** Ekrandaki geçici WPA2 ağına bağlanıp belirtilen yerel adresi aç. Ana ve yedek Wi-Fi, yerel kota aktarıcısı, sağlayıcı seçimi ve yüz süreleri burada ayarlanır.
- **Yüz süreleri:** Gemini / Claude / OpenAI / Özet için 5 / 5 / 5 / 8 saniye varsayılan. Her yüz 3–60 saniye arasında ayarlanabilir; gizli yüzlerin ayarı korunur.
- Kurulum 5 dakika sonra kapanır. Kurulum sırasında 3 saniye basılı tutmak veya web sayfasında iptal etmek kayıt yapmadan çıkar.
- **10 dakika dokunulmazsa** yalnızca ekranın arka ışığı söner. İlk dokunuş yüzü değiştirmeden ekranı uyandırır. Bağlantı ve kota sorgulaması arka ışık kapalıyken de sürer.
- Saat yerel aktarıcıyı 30 saniyede bir sorgular. Gemini yüzü yalnızca **OpenClaw Google AI Ultra pilotunun aylık** kotasını gösterir; Gemini uygulaması veya Antigravity kotasıyla karıştırılmaz. Resmi OpenClaw sürümünün aylık kota desteği gerektiğinden [İngilizce kılavuzdaki](../README.md#live-data-optional) sürüm notuna bakın.

[Görseller](../README.md) yalnızca örnek veri içerir. Kurulum portalı ağ ve yerel erişim bilgileri içindir; sağlayıcı şifresi veya API anahtarı girilmez. [Donanım derleme adımları](../README.md#hardware-build).

Önceki otomatik uyku derlemesinde fiziksel açılış, Wi-Fi bağlantısı ve canlı kota verisi alımı doğrulandı; dokunarak ve kaydırarak gezinme cihazda denendi. 10 dakikalık eşik ve uyanma durumu, açılış etiketinin iki biçimi ve portal güvenliği bilgisayar testlerinden geçti. Fiziksel cihazda 10 dakika sonunda ekranın sönmesi ve tekrar uyanması, yeni açılış görseli ve telefondan kurulum ağına bağlanıp ayar kaydetme henüz uçtan uca doğrulanmadı. Portal görseli bir örnek taslaktır.

## Açılışta isteğe bağlı etiket

Varsayılan açılışta kişisel etiket gösterilmez. Yerel bir etiket için `MayloQuotaDial/LocalBrand.h` dosyasını oluşturup `#define MAYLO_BOOT_LABEL "YOUR LABEL"` satırını ekleyin ve yeniden derleyin. Kısa, düz ASCII bir metin seçin. Bu dosya Git tarafından yok sayılır; kişisel etiketi depoya eklemeyin.


## İsteğe bağlı çevrimdışı ses

Normal derleme mikrofonu çalıştırmaz. [Ayrı sesli derleme](../voice/README.md) varsayılan olarak kapalı başlar; Wi-Fi kurulumunda **Time on each face** bölümündeki **Offline voice / Ses** seçilip kaydedilince açılır. “Gemini”, “Claude” veya “Open A I” tanınırsa seçili yüz yaklaşık 20 saniye odakta kalır. İşlem cihazın içinde gerçekleşir; ses kaydedilmez veya yüklenmez, ücretli model çağrısı yapılmaz. Ses tanıma olayları fiziksel cihazda görüldü; her telaffuz ve ortamda çalışması garanti değildir.

Bu sürüm farklı bir bölüm düzeni kullanır. Yüklemeden önce özel bir yedek alın, geri dönüşü planlayın ve [sesli derleme kılavuzundaki](../voice/README.md) kartı, model dosyasını ve adresleri doğrulayın.
