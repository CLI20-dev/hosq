#pragma once

#include <algorithm>
#include <array>
#include <random>
#include <string_view>

#include "cases/mixed-types.hh"

namespace hosq_bench {

inline auto long_unicode() -> PlainDoc {
  // Multilingual notices for a public library. Shuffle whole passages so each
  // record has different text while preserving sentences and UTF-8 boundaries.
  constexpr std::array<std::string_view, 24> notices = {
      "土曜日の朗読会は中庭で開きます。雨の日は二階の閲覧室にお集まりください。"
      "予約は不要です。",
      "古い地図を広げて、川の流れや駅前の街並みがどう変わったか見比べてみましょ"
      "う。拡大鏡は受付で貸し出します。",
      "本周的读书会讨论城市里的老树。请带上你喜欢的一段文字，我们会留出时间让每"
      "个人分享自己的故事。",
      "展厅入口处有一张手绘地图，标出了附近的书店和安静的散步路线。参观结束后可"
      "以带一份回家。",
      "이번 주에는 동네 사람들이 직접 찍은 사진을 전시합니다. 사진 아래에 적힌 "
      "짧은 이야기도 함께 읽어 보세요.",
      "어린이 자료실 창가에 그림책을 모아 두었습니다. 책을 다 읽은 뒤에는 "
      "마음에 드는 장면을 엽서에 그려 보세요.",
      "Les archives du quartier ouvrent samedi après-midi. Une bibliothécaire "
      "vous aidera à retrouver les photographies de votre rue et à lire les "
      "légendes manuscrites.",
      "Pour écouter les entretiens, prenez un casque à l’accueil. Chaque "
      "enregistrement est accompagné d’une transcription que vous pouvez "
      "consulter à votre rythme.",
      "El taller de encuadernación empieza el miércoles. Traiga un cuaderno "
      "usado si quiere reparar el lomo; la biblioteca facilitará el papel, el "
      "hilo y las herramientas.",
      "En la sala de música se conservan grabaciones de antiguas fiestas del "
      "barrio. Pregunte en el mostrador si desea volver a escuchar una canción "
      "o consultar su letra.",
      "Im Lesegarten stehen die Stühle unter den großen Bäumen. Wer in Ruhe "
      "arbeiten möchte, findet im Obergeschoss weitere Plätze mit Steckdosen "
      "und gutem Licht.",
      "Für die Ausstellung suchen wir Briefe und Postkarten aus der "
      "Nachbarschaft. Die Originale bleiben bei Ihnen; wir fertigen mit Ihrer "
      "Erlaubnis digitale Kopien an.",
      "تستضيف المكتبة مساء الخميس لقاءً مع مترجمة من الحي. يمكن للزوار إحضار "
      "كتاب بلغتين ومناقشة الكلمات التي يصعب نقلها من لغة إلى أخرى.",
      "تجدون بجانب النافذة ألبوماً لصور السوق القديم. إذا تعرفتم على أحد "
      "الأماكن، فاكتبوا اسمه على بطاقة وضعوها إلى جانب الصورة.",
      "रविवार को पुस्तकालय में बच्चों के लिए कहानी पढ़ने का कार्यक्रम है। अपनी पसंद की किताब "
      "साथ लाएँ और कहानी के बाद उसके बारे में बात करें।",
      "पुराने अखबारों की प्रतियाँ पहली मंजिल पर रखी हैं। किसी खास तारीख का अंक देखने के लिए "
      "डेस्क पर बैठे कर्मचारी से मदद लें।",
      "The local history desk has a new collection of field recordings. Choose "
      "a walk on the map, put on the headphones and listen to the streets as "
      "they sounded fifty years ago.",
      "Visite guidate alla collezione di giornali si tengono ogni giovedì. "
      "Durante la visita si possono sfogliare le copie digitali e confrontare i "
      "titoli pubblicati lo stesso giorno in città diverse.",
      "W czytelni na piętrze można obejrzeć fotografie dawnej stacji kolejowej. "
      "Przy każdym zdjęciu podano rok wykonania oraz krótki opis miejsca, z "
      "którego fotograf patrzył na peron.",
      "Для встречи с читателями мы подготовили письма и дневники "
      "путешественников. Гости смогут проследить их маршруты на карте и "
      "послушать короткие отрывки в исполнении актёров.",
      "Στην είσοδο θα βρείτε το πρόγραμμα των ανοιχτών μαθημάτων. Οι "
      "συναντήσεις γίνονται κάθε Τετάρτη και οι συμμετέχοντες μπορούν να "
      "δανειστούν το υλικό για μία εβδομάδα.",
      "Sessiz çalışma salonunda masaların yanında okuma lambaları bulunur. Bir "
      "kitabı rafta bulamazsanız başlığını görevliye söyleyin; başka bir "
      "şubeden getirilmesini isteyebilirsiniz.",
      "U večernjim satima čitaonica postaje mjesto za razgovor o knjigama. Na "
      "polici uz prozor čekaju naslovi koje su čitatelji preporučili tijekom "
      "prošlog mjeseca.",
      "Na próxima sexta-feira, a biblioteca recebe um grupo de leitores para "
      "conversar sobre poesia. Quem quiser pode trazer um poema e lê-lo em voz "
      "alta, na língua que preferir."};
  constexpr std::size_t kTargetBytes = 4096;
  std::mt19937 rng(3879);
  auto out = mixed_types();
  for (auto& row : out.records) {
    auto order = notices;
    for (auto remaining = order.size(); remaining > 1; --remaining) {
      std::swap(order[remaining - 1], order[rng() % remaining]);
    }
    row.name.clear();
    row.name.reserve(kTargetBytes);
    for (auto passage : order) {
      if (row.name.size() + 1 + passage.size() > kTargetBytes) continue;
      if (!row.name.empty()) row.name += ' ';
      row.name += passage;
    }
  }
  return out;
}

}  // namespace hosq_bench
