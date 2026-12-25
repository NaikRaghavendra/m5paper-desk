#!/usr/bin/env python3
"""
Build offline assets for M5Paper Color Desk Display (LittleFS `data/` directory):
  1. data/data/de_en.tsv      - Curated German -> English dictionary (A1-C1, with articles & examples)
  2. data/data/gita_pack.bin  - Bhagavad Gita across all 18 chapters with HarfBuzz-shaped
                                1-bit RLE Devanagari bitmaps (full + compact dashboard sizes)
  3. data/photos/sunrise.s6   - Sample 600x400 Spectra 6 dithered desk art
  4. data/photos/mandala.s6   - Sample 600x400 Spectra 6 geometric mandala

Requires: Pillow (with libraqm/HarfBuzz) and a Devanagari TrueType font.
Run: python3 tools/build_assets.py [--gita-json path/to/full_700.json]
"""

import argparse
import json
import math
import os
import re
import struct
import sys
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageFont, features

ROOT = Path(__file__).resolve().parent.parent
DATA_DIR = ROOT / "data" / "data"
PHOTOS_DIR = ROOT / "data" / "photos"

# Native Spectra 6 RGB reference values for Floyd-Steinberg dithering
S6_RGB = [
    (0, 0, 0),       # 0: Black
    (255, 255, 255), # 1: White
    (255, 225, 0),   # 2: Yellow
    (210, 25, 25),   # 3: Red
    (20, 65, 210),   # 4: Blue
    (25, 145, 55),   # 5: Green
]

FONT_CANDIDATES = [
    "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Bold.ttf",
    "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf",
    "/usr/share/fonts/truetype/noto/NotoSerifDevanagari-Bold.ttf",
    "/usr/share/fonts/truetype/lohit-devanagari/Lohit-Devanagari.ttf",
    "/usr/share/fonts/lohit-devanagari-fonts/Lohit-Devanagari.ttf",
    "/usr/share/fonts/google-droid-sans-fonts/DroidSansDevanagari-Regular.ttf",
    "/usr/share/fonts/truetype/freefont/FreeSansBold.ttf",
    "/usr/share/fonts/truetype/freefont/FreeSerifBold.ttf",
    "/usr/share/fonts/truetype/freefont/FreeSerif.ttf",
]

# ============================================================================
# Curated German -> English Dictionary (120 high-value everyday + cultural words)
# Format: (article/tag, word, part_of_speech, english, example_de, example_en)
# ============================================================================
GERMAN_WORDS = [
    ("der", "Augenblick", "noun", "moment, instant", "Einen Augenblick, bitte.", "One moment, please."),
    ("die", "Gelassenheit", "noun", "calmness, serenity, composure", "Mit Ruhe und Gelassenheit ans Ziel.", "Reach the goal with calm and serenity."),
    ("das", "Fernweh", "noun", "wanderlust, longing for faraway places", "Im Winter bekomme ich immer Fernweh.", "In winter I always get wanderlust."),
    ("die", "Gemütlichkeit", "noun", "coziness, warmth, pleasant atmosphere", "Das Cafe strahlt viel Gemuetlichkeit aus.", "The cafe radiates great coziness."),
    ("der", "Feierabend", "noun", "end of the workday, evening off", "Um sechs Uhr habe ich endlich Feierabend.", "At six o'clock I finally finish work."),
    ("das", "Gleichgewicht", "noun", "balance, equilibrium", "Arbeit und Freizeit brauchen Gleichgewicht.", "Work and leisure need balance."),
    ("die", "Zuversicht", "noun", "confidence, optimism, trust", "Wir blicken mit Zuversicht in die Zukunft.", "We look to the future with confidence."),
    ("der", "Fortschritt", "noun", "progress, advancement", "Jeder kleine Schritt ist ein Fortschritt.", "Every small step is progress."),
    ("das", "Verständnis", "noun", "understanding, sympathy", "Vielen Dank fuer Ihr Verstaendnis.", "Thank you very much for your understanding."),
    ("die", "Aufmerksamkeit", "noun", "attention, mindfulness", "Danke fuer Ihre Aufmerksamkeit.", "Thank you for your attention."),
    ("der", "Alltag", "noun", "everyday life, daily routine", "Musik macht den Alltag schoener.", "Music makes everyday life nicer."),
    ("das", "Abenteuer", "noun", "adventure", "Jeder neue Tag ist ein Abenteuer.", "Every new day is an adventure."),
    ("die", "Gewohnheit", "noun", "habit, custom", "Gute Gewohnheiten praegen das Leben.", "Good habits shape life."),
    ("der", "Eindruck", "noun", "impression", "Der erste Eindruck zaehlt oft sehr.", "The first impression often counts a lot."),
    ("das", "Erlebnis", "noun", "experience, event", "Die Reise war ein unvergessliches Erlebnis.", "The trip was an unforgettable experience."),
    ("die", "Begeisterung", "noun", "enthusiasm, excitement", "Sie erzaehlte mit grosser Begeisterung.", "She spoke with great enthusiasm."),
    ("der", "Zusammenhang", "noun", "context, connection", "Im Zusammenhang ergibt das Sinn.", "In context that makes sense."),
    ("das", "Wetter", "noun", "weather", "Heute bleibt das Wetter sonnig und mild.", "Today the weather stays sunny and mild."),
    ("die", "Entscheidung", "noun", "decision, choice", "Das war eine kluge Entscheidung.", "That was a wise decision."),
    ("der", "Erfolg", "noun", "success, achievement", "Viel Erfolg bei deinem neuen Projekt!", "Much success with your new project!"),
    ("das", "Gespräch", "noun", "conversation, talk", "Wir hatten ein sehr gutes Gespraech.", "We had a very good conversation."),
    ("die", "Möglichkeit", "noun", "possibility, opportunity", "Es gibt immer eine neue Moeglichkeit.", "There is always a new opportunity."),
    ("der", "Gedanke", "noun", "thought, idea", "Das ist ein wunderbarer Gedanke.", "That is a wonderful thought."),
    ("das", "Vertrauen", "noun", "trust, faith", "Vertrauen waechst ueber die Zeit.", "Trust grows over time."),
    ("die", "Geduld", "noun", "patience", "Mit Geduld erreicht man viel.", "With patience one achieves much."),
    ("der", "Mut", "noun", "courage, bravery", "Manchmal braucht man einfach Mut.", "Sometimes one simply needs courage."),
    ("das", "Wissen", "noun", "knowledge", "Wissen ist ein wertvoller Schatz.", "Knowledge is a valuable treasure."),
    ("die", "Erfahrung", "noun", "experience", "Aus Erfahrung lernt man am besten.", "One learns best from experience."),
    ("der", "Anfang", "noun", "beginning, start", "Aller Anfang ist schwer.", "Every beginning is hard."),
    ("das", "Ziel", "noun", "goal, destination", "Wir haben unser Ziel fast erreicht.", "We have almost reached our goal."),
    ("die", "Zukunft", "noun", "future", "Die Zukunft beginnt genau jetzt.", "The future begins right now."),
    ("der", "Weg", "noun", "way, path, road", "Der Weg ist das Ziel.", "The journey is the destination."),
    ("das", "Leben", "noun", "life", "Das Leben steckt voller Ueberraschungen.", "Life is full of surprises."),
    ("die", "Zeit", "noun", "time", "Nimm dir heute etwas Zeit fuer dich.", "Take a little time for yourself today."),
    ("der", "Morgen", "noun", "morning", "Der fruehe Morgen ist herrlich still.", "Early morning is wonderfully quiet."),
    ("das", "Buch", "noun", "book", "Ich lese abends gern ein gutes Buch.", "In the evening I enjoy reading a good book."),
    ("die", "Sprache", "noun", "language, speech", "Eine neue Sprache oeffnet neue Welten.", "A new language opens new worlds."),
    ("der", "Freund", "noun", "friend", "Ein guter Freund hoert immer zu.", "A good friend always listens."),
    ("das", "Haus", "noun", "house, home", "Unser Haus hat einen kleinen Garten.", "Our house has a small garden."),
    ("die", "Arbeit", "noun", "work, job", "Die Arbeit macht mir heute viel Spass.", "Work is a lot of fun for me today."),
    ("der", "Schreibtisch", "noun", "desk", "Mein Schreibtisch ist heute ordentlich.", "My desk is tidy today."),
    ("das", "Fenster", "noun", "window", "Oeffne bitte kurz das Fenster.", "Please open the window briefly."),
    ("die", "Sonne", "noun", "sun", "Die Sonne scheint durch das Fenster.", "The sun shines through the window."),
    ("der", "Regen", "noun", "rain", "Nach dem Regen riecht die Luft frisch.", "After the rain the air smells fresh."),
    ("das", "Licht", "noun", "light", "Das warme Licht am Abend ist angenehm.", "The warm light in the evening is pleasant."),
    ("die", "Ruhe", "noun", "quiet, peace, rest", "In der Ruhe liegt die Kraft.", "In stillness lies strength."),
    ("der", "Kaffee", "noun", "coffee", "Morgens trinke ich gern eine Tasse Kaffee.", "In the morning I enjoy a cup of coffee."),
    ("das", "Wasser", "noun", "water", "Trink ueber den Tag genug Wasser.", "Drink enough water throughout the day."),
    ("die", "Musik", "noun", "music", "Leise Musik hilft beim Konzentrieren.", "Soft music helps with concentrating."),
    ("der", "Berg", "noun", "mountain", "Vom Berg hat man eine weite Aussicht.", "From the mountain you have a wide view."),
    ("das", "Meer", "noun", "sea, ocean", "Das Rauschen des Meeres beruhigt mich.", "The sound of the sea calms me."),
    ("die", "Natur", "noun", "nature", "Ein Spaziergang in der Natur tut gut.", "A walk in nature does you good."),
    ("der", "Spaziergang", "noun", "walk, stroll", "Nach dem Essen machen wir einen Spaziergang.", "After the meal we take a walk."),
    ("das", "Geschenk", "noun", "gift, present", "Zeit ist das schoenste Geschenk.", "Time is the nicest gift."),
    ("die", "Freude", "noun", "joy, delight", "Kleine Dinge bringen oft grosse Freude.", "Small things often bring great joy."),
    ("der", "Dank", "noun", "thanks, gratitude", "Herzlichen Dank fuer deine Hilfe!", "Heartfelt thanks for your help!"),
    ("das", "Lächeln", "noun", "smile", "Ein Laecheln kostet nichts.", "A smile costs nothing."),
    ("die", "Hoffnung", "noun", "hope", "Die Hoffnung stirbt zuletzt.", "Hope dies last."),
    ("der", "Traum", "noun", "dream", "Verfolge deinen Traum Schritt fuer Schritt.", "Follow your dream step by step."),
    ("das", "Wort", "noun", "word", "Ein freundliches Wort wirkt Wunder.", "A kind word works wonders."),
    ("die", "Frage", "noun", "question", "Das ist eine sehr wichtige Frage.", "That is a very important question."),
    ("der", "Plan", "noun", "plan", "Wir haben einen klaren Plan fuer heute.", "We have a clear plan for today."),
    ("das", "Projekt", "noun", "project", "Das Projekt kommt gut voran.", "The project is progressing well."),
    ("die", "Idee", "noun", "idea", "Ich habe gerade eine tolle Idee!", "I just had a great idea!"),
    ("der", "Vorschlag", "noun", "suggestion, proposal", "Danke fuer den hilfreichen Vorschlag.", "Thanks for the helpful suggestion."),
    ("das", "Ergebnis", "noun", "result, outcome", "Das Ergebnis kann sich sehen lassen.", "The result is impressive."),
    ("die", "Lösung", "noun", "solution", "Gemeinsam finden wir eine Loesung.", "Together we will find a solution."),
    ("der", "Grund", "noun", "reason, ground", "Alles hat einen guten Grund.", "Everything has a good reason."),
    ("das", "Beispiel", "noun", "example", "Kannst du ein kurzes Beispiel nennen?", "Can you give a short example?"),
    ("die", "Regel", "noun", "rule", "Keine Regel ohne Ausnahme.", "No rule without an exception."),
    ("der", "Unterschied", "noun", "difference", "Kleine Details machen den Unterschied.", "Small details make the difference."),
    ("das", "Detail", "noun", "detail", "Achte auf jedes kleine Detail.", "Pay attention to every small detail."),
    ("die", "Qualität", "noun", "quality", "Qualitaet ist wichtiger als Menge.", "Quality is more important than quantity."),
    ("der", "Blick", "noun", "glance, view, gaze", "Ein Blick aus dem Fenster genuegt.", "One glance out the window is enough."),
    ("das", "Bild", "noun", "picture, image", "Ein Bild sagt mehr als tausend Worte.", "A picture speaks a thousand words."),
    ("die", "Farbe", "noun", "color", "Blau ist meine Lieblingsfarbe.", "Blue is my favorite color."),
    ("der", "Klang", "noun", "sound, tone", "Der Klang der Gitarre ist sehr warm.", "The sound of the guitar is very warm."),
    ("das", "Gefühl", "noun", "feeling, sense", "Ich habe dabei ein gutes Gefuehl.", "I have a good feeling about it."),
    ("die", "Erinnerung", "noun", "memory, reminder", "Schoene Erinnerungen bleiben fuer immer.", "Fond memories stay forever."),
    ("der", "Kalender", "noun", "calendar", "Ich trage den Termin im Kalender ein.", "I am adding the appointment to the calendar."),
    ("v.", "entdecken", "verb", "to discover, to explore", "Es gibt noch so viel zu entdecken.", "There is still so much to discover."),
    ("v.", "verstehen", "verb", "to understand", "Jetzt verstehe ich den Zusammenhang.", "Now I understand the connection."),
    ("v.", "entwickeln", "verb", "to develop, to evolve", "Wir entwickeln eine neue Anwendung.", "We are developing a new application."),
    ("v.", "gelingen", "verb", "to succeed, to turn out well", "Mit Uebung wird es sicher gelingen.", "With practice it will surely succeed."),
    ("v.", "erinnern", "verb", "to remember, to remind", "Ich erinnere mich gern an Berlin.", "I fondly remember Berlin."),
    ("v.", "vorbereiten", "verb", "to prepare", "Ich bereite die Praesentation vor.", "I am preparing the presentation."),
    ("v.", "genießen", "verb", "to enjoy, to savor", "Geniesse den ruhigen Sonntagmorgen.", "Enjoy the quiet Sunday morning."),
    ("v.", "entscheiden", "verb", "to decide", "Wir entscheiden das morgen frueh.", "We will decide that tomorrow morning."),
    ("v.", "überlegen", "verb", "to think over, to consider", "Lass mich kurz darueber ueberlegen.", "Let me think about that briefly."),
    ("v.", "verändern", "verb", "to change, to transform", "Kleine Schritte veraendern viel.", "Small steps change a lot."),
    ("v.", "erreichen", "verb", "to reach, to achieve", "Wir erreichen den Bahnhof rechtzeitig.", "We reach the station on time."),
    ("v.", "beobachten", "verb", "to observe, to watch", "Ich beobachte gern die Wolken.", "I enjoy watching the clouds."),
    ("v.", "ausruhen", "verb", "to rest, to relax", "Nach der Arbeit solltest du dich ausruhen.", "After work you should rest."),
    ("v.", "zuhören", "verb", "to listen attentively", "Aktiv zuzuhoeren ist eine Kunst.", "Listening actively is an art."),
    ("v.", "ermutigen", "verb", "to encourage", "Seine Worte haben mich ermutigt.", "His words encouraged me."),
    ("v.", "gestalten", "verb", "to shape, to design", "Wir gestalten unseren Tag bewusst.", "We shape our day consciously."),
    ("adj.", "zuverlässig", "adjective", "reliable, dependable", "Dieses Geraet arbeitet sehr zuverlaessig.", "This device works very reliably."),
    ("adj.", "neugierig", "adjective", "curious, inquisitive", "Bleib immer offen und neugierig.", "Always stay open and curious."),
    ("adj.", "dankbar", "adjective", "grateful, thankful", "Ich bin fuer jeden guten Tag dankbar.", "I am grateful for every good day."),
    ("adj.", "aufmerksam", "adjective", "attentive, observant", "Sie ist eine aufmerksame Zuhoererin.", "She is an attentive listener."),
    ("adj.", "nachhaltig", "adjective", "sustainable, lasting", "Wir suchen eine nachhaltige Loesung.", "We are looking for a sustainable solution."),
    ("adj.", "sorgfältig", "adjective", "careful, thorough", "Er arbeitet ruhig und sorgfaeltig.", "He works calmly and thoroughly."),
    ("adj.", "angenehm", "adjective", "pleasant, comfortable", "Heute ist die Temperatur sehr angenehm.", "Today the temperature is very pleasant."),
    ("adj.", "beeindruckend", "adjective", "impressive, remarkable", "Die Aussicht war wirklich beeindruckend.", "The view was truly impressive."),
    ("adj.", "selbstständig", "adjective", "independent, self-reliant", "Sie loest Aufgaben sehr selbstaendig.", "She solves tasks very independently."),
    ("adj.", "gelassen", "adjective", "calm, composed, relaxed", "Auch unter Druck bleibt er gelassen.", "Even under pressure he stays calm."),
    ("adj.", "wertvoll", "adjective", "valuable, precious", "Jede Erfahrung ist wertvoll.", "Every experience is valuable."),
    ("adj.", "vielfältig", "adjective", "diverse, varied", "Die indische Kueche ist sehr vielfaeltig.", "Indian cuisine is very diverse."),
    ("adj.", "eindeutig", "adjective", "clear, unambiguous", "Das Zeichen ist vollkommen eindeutig.", "The sign is completely clear."),
    ("adj.", "beharrlich", "adjective", "persistent, steadfast", "Wer beharrlich bleibt, lernt schnell.", "Whoever stays persistent learns quickly."),
    ("adv.", "allmählich", "adverb", "gradually, little by little", "Allmaehlich wird es draussen heller.", "Gradually it is getting brighter outside."),
    ("adv.", "trotzdem", "adverb", "nevertheless, still, anyway", "Es regnet, trotzdem gehen wir raus.", "It is raining, nevertheless we go out."),
    ("adv.", "inzwischen", "adverb", "meanwhile, by now", "Inzwischen spreche ich besser Deutsch.", "By now I speak German better."),
    ("adv.", "übrigens", "adverb", "by the way", "Uebrigens, hast du schon gegessen?", "By the way, have you eaten yet?"),
    ("adv.", "unbedingt", "adverb", "absolutely, definitely", "Das musst du unbedingt einmal sehen!", "You definitely have to see that once!"),
    ("phr.", "Alles Gute", "phrase", "all the best", "Alles Gute zum neuen Jahr!", "All the best for the new year!"),
    ("phr.", "Kein Problem", "phrase", "no problem", "Kein Problem, ich helfe dir gern.", "No problem, I am happy to help you."),
    ("phr.", "Auf jeden Fall", "phrase", "definitely, in any case", "Das machen wir auf jeden Fall!", "We will definitely do that!"),
    ("phr.", "Nach und nach", "phrase", "little by little, gradually", "Nach und nach wird alles klarer.", "Little by little everything gets clearer."),
    ("phr.", "Schritt für Schritt", "phrase", "step by step", "Schritt fuer Schritt zum grossen Ziel.", "Step by step toward the big goal."),
]

# ============================================================================
# Bhagavad Gita Authentic Verses across all 18 Chapters (36 iconic shlokas)
# Can also be replaced with any full 700-verse JSON using --gita-json
# ============================================================================
DEFAULT_GITA_VERSES = [
    (1, 1,
     "धर्मक्षेत्रे कुरुक्षेत्रे समवेता युयुत्सवः ।\nमामकाः पाण्डवाश्चैव किमकुर्वत सञ्जय ॥",
     "dharmakṣetre kurukṣetre samavetā yuyutsavaḥ | māmakāḥ pāṇḍavāścaiva kimakurvata sañjaya ||",
     "Dhritarashtra asked: O Sanjaya, assembled on the sacred field of Kurukshetra, eager to fight, what did my sons and the sons of Pandu do?"),
    (2, 14,
     "मात्रास्पर्शास्तु कौन्तेय शीतोष्णसुखदुःखदाः ।\nआगमापायिनोऽनित्यास्तांस्तितिक्षस्व भारत ॥",
     "mātrāsparśāstu kaunteya śītoṣṇasukhaduḥkhadāḥ | āgamāpāyino'nityāstāṃstitikṣasva bhārata ||",
     "Contacts of the senses with their objects bring cold and heat, pleasure and pain. They come and go and are impermanent; endure them steadily, O Arjuna."),
    (2, 20,
     "न जायते म्रियते वा कदाचिन्\nनायं भूत्वा भविता वा न भूयः ।",
     "na jāyate mriyate vā kadācin nāyaṃ bhūtvā bhavitā vā na bhūyaḥ |",
     "The soul is never born nor does it ever die; having come to be, it never ceases to exist. Unborn, eternal, everlasting, it is not slain when the body is slain."),
    (2, 22,
     "वासांसि जीर्णानि यथा विहाय\nनवानि गृह्णाति नरोऽपराणि ।",
     "vāsāṃsi jīrṇāni yathā vihāya navāni gṛhṇāti naro'parāṇi |",
     "Just as a person casts off worn-out garments and puts on new ones, so the embodied soul casts off worn-out bodies and enters others that are new."),
    (2, 47,
     "कर्मण्येवाधिकारस्ते मा फलेषु कदाचन ।\nमा कर्मफलहेतुर्भूर्मा ते सङ्गोऽस्त्वकर्मणि ॥",
     "karmaṇyevādhikāraste mā phaleṣu kadācana | mā karmaphalaheturbhūrmā te saṅgo'stvakarmaṇi ||",
     "You have a right to action alone, never to its fruits. Let not the fruits of action be your motive, nor let your attachment be to inaction."),
    (2, 48,
     "योगस्थः कुरु कर्माणि सङ्गं त्यक्त्वा धनञ्जय ।\nसिद्ध्यसिद्ध्योः समो भूत्वा समत्वं योग उच्यते ॥",
     "yogasthaḥ kuru karmāṇi saṅgaṃ tyaktvā dhanañjaya | siddhyasiddhyoḥ samo bhūtvā samatvaṃ yoga ucyate ||",
     "Steadfast in yoga, perform your duties abandoning attachment, remaining even-minded in success and failure. Such equanimity is called yoga."),
    (2, 50,
     "बुद्धियुक्तो जहातीह उभे सुकृतदुष्कृते ।\nतस्माद्योगाय युज्यस्व योगः कर्मसु कौशलम् ॥",
     "buddhiyukto jahātīha ubhe sukṛtaduṣkṛte | tasmādyogāya yujyasva yogaḥ karmasu kauśalam ||",
     "Endowed with wisdom, one rises above both good and bad outcomes here. Therefore devote yourself to yoga—yoga is excellence and skill in action."),
    (2, 62,
     "ध्यायतो विषयान्पुंसः सङ्गस्तेषूपजायते ।\nसङ्गात्सञ्जायते कामः कामात्क्रोधोऽभिजायते ॥",
     "dhyāyato viṣayānpuṃsaḥ saṅgasteṣūpajāyate | saṅgātsañjāyate kāmaḥ kāmātkrodho'bhijāyate ||",
     "Dwelling on sense objects gives rise to attachment; from attachment springs craving, and from unfulfilled craving arises anger."),
    (2, 70,
     "आपूर्यमाणमचलप्रतिष्ठं\nसमुद्रमापः प्रविशन्ति यद्वत् ।",
     "āpūryamāṇamacalapratiṣṭhaṃ samudramāpaḥ praviśanti yadvat |",
     "As rivers flow into the ever-full, unmoving ocean without disturbing it, so one into whom desires enter without agitation attains true peace."),
    (3, 8,
     "नियतं कुरु कर्म त्वं कर्म ज्यायो ह्यकर्मणः ।\nशरीरयात्रापि च ते न प्रसिद्ध्येदकर्मणः ॥",
     "niyataṃ kuru karma tvaṃ karma jyāyo hyakarmaṇaḥ | śarīrayātrāpi ca te na prasiddhyedakarmaṇaḥ ||",
     "Perform your prescribed duty, for action is superior to inaction. Even the maintenance of your physical body would not be possible without action."),
    (3, 19,
     "तस्मादसक्तः सततं कार्यं कर्म समाचर ।\nअसक्तो ह्याचरन्कर्म परमाप्नोति पूरुषः ॥",
     "tasmādasaktaḥ satataṃ kāryaṃ karma samācara | asakto hyācarankarma paramāpnoti pūruṣaḥ ||",
     "Therefore, without attachment, always perform the work that needs to be done; for by acting without attachment, one attains the Supreme."),
    (3, 21,
     "यद्यदाचरति श्रेष्ठस्तत्तदेवेतरो जनः ।\nस यत्प्रमाणं कुरुते लोकस्तदनुवर्तते ॥",
     "yadyadācarati śreṣṭhastattadevetaro janaḥ | sa yatpramāṇaṃ kurute lokastadanuvartate ||",
     "Whatever a noble person does, others follow; whatever standard they set by example, the world pursues."),
    (4, 7,
     "यदा यदा हि धर्मस्य ग्लानिर्भवति भारत ।\nअभ्युत्थानमधर्मस्य तदात्मानं सृजाम्यहम् ॥",
     "yadā yadā hi dharmasya glānirbhavati bhārata | abhyutthānamadharmasya tadātmānaṃ sṛjāmyaham ||",
     "Whenever there is a decline in righteousness and a rise of unrighteousness, O Bharata, then I manifest Myself."),
    (4, 8,
     "परित्राणाय साधूनां विनाशाय च दुष्कृताम् ।\nधर्मसंस्थापनार्थाय सम्भवामि युगे युगे ॥",
     "paritrāṇāya sādhūnāṃ vināśāya ca duṣkṛtām | dharmasaṃsthāpanārthāya sambhavāmi yuge yuge ||",
     "For the protection of the virtuous, for the removal of evil, and to re-establish dharma firmly, I appear age after age."),
    (4, 38,
     "न हि ज्ञानेन सदृशं पवित्रमिह विद्यते ।\nतत्स्वयं योगसंसिद्धः कालेनात्मनि विन्दति ॥",
     "na hi jñānena sadṛśaṃ pavitramiha vidyate | tatsvayaṃ yogasaṃsiddhaḥ kālenātmani vindati ||",
     "Indeed, nothing in this world is as purifying as true knowledge. One perfected in yoga discovers it within oneself in due time."),
    (5, 10,
     "ब्रह्मण्याधाय कर्माणि सङ्गं त्यक्त्वा करोति यः ।\nलिप्यते न स पापेन पद्मपत्रमिवाम्भसा ॥",
     "brahmaṇyādhāya karmāṇi saṅgaṃ tyaktvā karoti yaḥ | lipyate na sa pāpena padmapatramivāmbhasā ||",
     "One who acts dedicating all deeds to the Eternal and letting go of attachment is untouched by sin, like a lotus leaf untouched by water."),
    (5, 18,
     "विद्याविनयसम्पन्ने ब्राह्मणे गवि हस्तिनि ।\nशुनि चैव श्वपाके च पण्डिताः समदर्शिनः ॥",
     "vidyāvinayasampanne brāhmaṇe gavi hastini | śuni caiva śvapāke ca paṇḍitāḥ samadarśinaḥ ||",
     "The truly wise look with equal vision upon a learned and humble sage, a cow, an elephant, a dog, and an outcast—seeing the same spirit in all."),
    (6, 5,
     "उद्धरेदात्मनात्मानं नात्मानमवसादयेत् ।\nआत्मैव ह्यात्मनो बन्धुरात्मैव रिपुरात्मनः ॥",
     "uddharedātmanātmānaṃ nātmānamavasādayet | ātmaiva hyātmano bandhurātmaiva ripurātmanaḥ ||",
     "Elevate yourself by your own mind; never degrade yourself. The mind alone is the friend of the self, and the mind alone can be its enemy."),
    (6, 17,
     "युक्ताहारविहारस्य युक्तचेष्टस्य कर्मसु ।\nयुक्तस्वप्नावबोधस्य योगो भवति दुःखहा ॥",
     "yuktāhāravihārasya yuktaceṣṭasya karmasu | yuktasvapnāvabodhasya yogo bhavati duḥkhahā ||",
     "For one who is balanced in eating and recreation, measured in action, and regulated in sleep and waking, yoga destroys all sorrow."),
    (6, 26,
     "यतो यतो निश्चरति मनश्चञ्चलमस्थिरम् ।\nततस्ततो नियम्यैतदात्मन्येव वशं नयेत् ॥",
     "yato yato niścarati manaścañcalamasthiram | tatastato niyamyaitadātmanyeva vaśaṃ nayet ||",
     "Whenever the restless and unsteady mind wanders away, gently restrain it and bring it back under the calm guidance of the Self."),
    (6, 35,
     "असंशयं महाबाहो मनो दुर्निग्रहं चलम् ।\nअभ्यासेन तु कौन्तेय वैराग्येण च गृह्यते ॥",
     "asaṃśayaṃ mahābāho mano durnigrahaṃ calam | abhyāsena tu kaunteya vairāgyeṇa ca gṛhyate ||",
     "Undoubtedly the mind is restless and difficult to curb; yet through steady practice and non-attachment, O Arjuna, it can indeed be mastered."),
    (7, 7,
     "मत्तः परतरं नान्यत्किञ्चिदस्ति धनञ्जय ।\nमयि सर्वमिदं प्रोतं सूत्रे मणिगणा इव ॥",
     "mattaḥ parataraṃ nānyatkiñcidasti dhanañjaya | mayi sarvamidaṃ protaṃ sūtre maṇigaṇā eva ||",
     "There is nothing higher than Me, O Arjuna. All this universe is strung upon Me like clusters of pearls upon a thread."),
    (8, 7,
     "तस्मात्सर्वेषु कालेषु मामनुस्मर युध्य च ।\nमय्यर्पितमनोबुद्धिर्मामेवैष्यस्यसंशयः ॥",
     "tasmātsarveṣu kāleṣu māmanusmara yudhya ca | mayyarpitamanobuddhirmāmevaiṣyasyasaṃśayaḥ ||",
     "Therefore, at all times remember the Divine and carry out your duty. With mind and intellect offered wholeheartedly, you will surely attain the highest."),
    (9, 22,
     "अनन्याश्चिन्तयन्तो मां ये जनाः पर्युपासते ।\nतेषां नित्याभियुक्तानां योगक्षेमं वहाम्यहम् ॥",
     "ananyāścintayanto māṃ ye janāḥ paryupāsate | teṣāṃ nityābhiyuktānāṃ yogakṣemaṃ vahāmyaham ||",
     "For those who worship with undivided devotion and steadfast contemplation, I personally preserve what they have and provide what they need."),
    (9, 26,
     "पत्रं पुष्पं फलं तोयं यो मे भक्त्या प्रयच्छति ।\nतदहं भक्त्युपहृतमश्नामि प्रयतात्मनः ॥",
     "patraṃ puṣpaṃ phalaṃ toyaṃ yo me bhaktyā prayacchati | tadahaṃ bhaktyupahṛtamaśnāmi prayatātmanaḥ ||",
     "Whoever offers Me with love and devotion a leaf, a flower, a fruit, or even water—that offering of a pure heart I gladly accept."),
    (10, 20,
     "अहमात्मा गुडाकेश सर्वभूताशयस्थितः ।\nअहमादिश्च मध्यं च भूतानामन्त एव च ॥",
     "ahamātmā guḍākeśa sarvabhūtāśayasthitaḥ | ahamādiśca madhyaṃ ca bhūtānāmanta eva ca ||",
     "I am the Self seated in the hearts of all beings, O Arjuna. I am the beginning, the middle, and also the end of all beings."),
    (11, 32,
     "कालोऽस्मि लोकक्षयकृत्प्रवृद्धो\nलोकान्समाहर्तुमिह प्रवृत्तः ।",
     "kālo'smi lokakṣayakṛtpravṛddho lokānsamāhartumiha pravṛttaḥ |",
     "I am mighty Time, the great transformer of worlds, moving irresistibly forward—reminding us to act as humble instruments of what is right."),
    (12, 13,
     "अद्वेष्टा सर्वभूतानां मैत्रः करुण एव च ।\nनिर्ममो निरहङ्कारः समदुःखसुखः क्षमी ॥",
     "adveṣṭā sarvabhūtānāṃ maitraḥ karuṇa eva ca | nirmamo nirahaṅkāraḥ samaduḥkhasukhaḥ kṣamī ||",
     "Free from malice toward any being, friendly and compassionate, without possessiveness or ego, balanced in joy and sorrow, and forgiving—such a person is dear to Me."),
    (13, 28,
     "समं पश्यन्हि सर्वत्र समवस्थितमीश्वरम् ।\nन हिनस्त्यात्मनात्मानं ततो याति परां गतिम् ॥",
     "samaṃ paśyanhi sarvatra samavasthitamīśvaram | na hinastyātmanātmānaṃ tato yāti parāṃ gatim ||",
     "Seeing the same Supreme Presence dwelling equally everywhere, one does not harm oneself or others, and thus reaches the highest goal."),
    (14, 22,
     "प्रकाशं च प्रवृत्तिं च मोहमेव च पाण्डव ।\nन द्वेष्टि सम्प्रवृत्तानि न निवृत्तानि काङ्क्षति ॥",
     "prakāśaṃ ca pravṛttiṃ ca mohameva ca pāṇḍava | na dveṣṭi sampravṛttāni na nivṛttāni kāṅkṣati ||",
     "One who neither resents clarity, activity, or inertia when they arise, nor craves them when they pass away, transcends the shifting moods of nature."),
    (15, 15,
     "सर्वस्य चाहं हृदि सन्निविष्टो\nमत्तः स्मृतिर्ज्ञानमपोहनं च ।",
     "sarvasya cāhaṃ hṛdi sanniviṣṭo mattaḥ smṛtirjñānamapohanaṃ ca |",
     "I am seated in the heart of all; from Me come memory, knowledge, and their removal. Through all wisdom, it is I who am to be known."),
    (16, 1,
     "अभयं सत्त्वसंशुद्धिर्ज्ञानयोगव्यवस्थितिः ।\nदानं दमश्च यज्ञश्च स्वाध्यायस्तप आर्जवम् ॥",
     "abhayaṃ sattvasaṃśuddhirjñānayogavyavasthitiḥ | dānaṃ damaśca yajñaśca svādhyāyastapa ārjavam ||",
     "Fearlessness, purity of heart, steadfastness in wisdom, charity, self-restraint, service, self-study, austerity, and uprightness are noble virtues."),
    (17, 15,
     "अनुद्वेगकरं वाक्यं सत्यं प्रियहितं च यत् ।\nस्वाध्यायाभ्यसनं चैव वाङ्मयं तप उच्यते ॥",
     "anudvegakaraṃ vākyaṃ satyaṃ priyahitaṃ ca yat | svādhyāyābhyasanaṃ caiva vāṅmayaṃ tapa ucyate ||",
     "Speech that causes no distress, that is truthful, kind, and beneficial, together with regular study—this is called the discipline of speech."),
    (17, 16,
     "मनःप्रसादः सौम्यत्वं मौनमात्मविनिग्रहः ।\nभावसंशुद्धिरित्येतत्तपो मानसमुच्यते ॥",
     "manaḥprasādaḥ saumyatvaṃ maunamātmavinigrahaḥ | bhāvasaṃśuddhirityetattapo mānasamucyate ||",
     "Serenity of mind, gentleness, silence, self-control, and purity of intent—these are called the discipline of the mind."),
    (18, 66,
     "सर्वधर्मान्परित्यज्य मामेकं शरणं व्रज ।\nअहं त्वां सर्वपापेभ्यो मोक्षयिष्यामि मा शुचः ॥",
     "sarvadharmānparityajya māmekaṃ śaraṇaṃ vraja | ahaṃ tvāṃ sarvapāpebhyo mokṣayiṣyāmi mā śucaḥ ||",
     "Setting aside all anxieties of conflicting paths, surrender with trust to the Divine alone. Do not grieve; you shall be freed from all sorrow."),
    (18, 78,
     "यत्र योगेश्वरः कृष्णो यत्र पार्थो धनुर्धरः ।\nतत्र श्रीर्विजयो भूतिर्ध्रुवा नीतिर्मतिर्मम ॥",
     "yatra yogeśvaraḥ kṛṣṇo yatra pārtho dhanurdharaḥ | tatra śrīrvijayo bhūtirdhruvā nītirmatirmama ||",
     "Wherever there is the master of yoga (wisdom) and wherever there is the resolute archer (action), there surely dwell grace, victory, prosperity, and righteousness."),
]


def find_devanagari_font() -> str:
    for path in FONT_CANDIDATES:
        if os.path.exists(path):
            return path
    raise FileNotFoundError(
        "No Devanagari TrueType font found. Install fonts-noto-core or fonts-lohit-deva."
    )


def packbits_encode(raw: bytes) -> bytes:
    """Simple PackBits RLE for 1-bit monochrome bitmaps."""
    out = bytearray()
    n = len(raw)
    i = 0
    while i < n:
        # Check for run of >= 3 identical bytes
        run = 1
        while i + run < n and raw[i + run] == raw[i] and run < 128:
            run += 1
        if run >= 3:
            out.append(257 - run)  # signed - (run - 1), i.e., 0x81..0xFF
            out.append(raw[i])
            i += run
        else:
            lit_start = i
            lit_len = 0
            while i < n and lit_len < 128:
                # stop if a run of >= 3 begins here
                if i + 2 < n and raw[i] == raw[i + 1] == raw[i + 2]:
                    break
                i += 1
                lit_len += 1
            out.append(lit_len - 1)  # 0..127 -> copy (N+1) literal bytes
            out.extend(raw[lit_start : lit_start + lit_len])
    return bytes(out)


def render_devanagari_rle(text: str, font_path: str, font_size: int, max_w: int, max_h: int):
    """Render HarfBuzz-shaped Devanagari text to a tight 1-bit MSB-first RLE bitmap."""
    layout_engine = ImageFont.Layout.RAQM if features.check("raqm") else ImageFont.Layout.BASIC
    font = ImageFont.truetype(font_path, font_size, layout_engine=layout_engine)

    # Word-wrap respecting explicit newlines
    lines = []
    dummy_img = Image.new("L", (16, 16), 255)
    dummy_draw = ImageDraw.Draw(dummy_img)

    for para in text.split("\n"):
        words = para.strip().split()
        cur = ""
        for w in words:
            trial = (cur + " " + w).strip()
            bbox = dummy_draw.textbbox((0, 0), trial, font=font)
            if bbox[2] - bbox[0] <= max_w or not cur:
                cur = trial
            else:
                lines.append(cur)
                cur = w
        if cur:
            lines.append(cur)

    # Render onto oversized grayscale canvas and trim
    line_h = int(font_size * 1.48)
    canvas_h = max(line_h * len(lines) + 20, max_h)
    img = Image.new("L", (max_w, canvas_h), 255)
    draw = ImageDraw.Draw(img)

    y = 4
    for line in lines:
        if y + font_size > max_h:
            break
        draw.text((2, y), line, font=font, fill=0)
        y += line_h

    # Threshold to 1-bit (ink = 1, background = 0)
    bw = img.point(lambda p: 255 if p < 155 else 0, mode="1")
    bbox = bw.getbbox()
    if not bbox:
        return 8, 8, packbits_encode(b"\x00" * 8)

    left, top, right, bottom = bbox
    right = min(right + 2, max_w)
    bottom = min(bottom + 2, max_h)
    cropped = bw.crop((left, top, right, bottom))
    w, h = cropped.size
    stride = (w + 7) // 8
    raw = bytearray(stride * h)
    px = cropped.load()
    for row in range(h):
        for col in range(w):
            if px[col, row]:
                raw[row * stride + (col >> 3)] |= (0x80 >> (col & 7))
    return w, h, packbits_encode(bytes(raw))


def render_devanagari_fit(text: str, font_path: str, sizes, max_w: int, max_h: int, center_lines: bool = False):
    """Wrap HarfBuzz-shaped Devanagari text and pick the largest font size where
    ALL wrapped lines fit completely inside (max_w, max_h) with zero dropped lines."""
    layout_engine = ImageFont.Layout.RAQM if features.check("raqm") else ImageFont.Layout.BASIC
    dummy_img = Image.new("L", (16, 16), 255)
    dummy_draw = ImageDraw.Draw(dummy_img)

    chosen = None
    for font_size in sizes:
        font = ImageFont.truetype(font_path, font_size, layout_engine=layout_engine)
        lines = []
        fits_w = True
        for para in text.split("\n"):
            words = para.strip().split()
            if not words:
                continue
            cur = ""
            for w in words:
                trial = (cur + " " + w).strip()
                bbox = dummy_draw.textbbox((0, 0), trial, font=font)
                if bbox[2] - bbox[0] <= max_w - 4:
                    cur = trial
                elif not cur:
                    cur = trial
                    fits_w = False
                else:
                    lines.append(cur)
                    cur = w
                    wb = dummy_draw.textbbox((0, 0), w, font=font)
                    if wb[2] - wb[0] > max_w - 4:
                        fits_w = False
            if cur:
                lines.append(cur)

        line_h = int(font_size * 1.48)
        est_h = len(lines) * line_h + 6
        if not fits_w or (est_h > max_h and font_size != sizes[-1]):
            continue

        canvas_h = max(est_h + 16, max_h + 16)
        img = Image.new("L", (max_w, canvas_h), 255)
        draw = ImageDraw.Draw(img)
        y = 4
        for line in lines:
            if center_lines:
                lb = draw.textbbox((0, 0), line, font=font)
                lw = lb[2] - lb[0]
                lx = max(2, (max_w - lw) // 2)
            else:
                lx = 2
            draw.text((lx, y), line, font=font, fill=0)
            y += line_h

        if center_lines:
            # Subtle 1px horizontal faux-bold so Devanagari strokes look crisp and weighty on e-ink
            img = ImageChops.darker(img, ImageChops.offset(img, 1, 0))
            bw = img.point(lambda p: 255 if p < 175 else 0, mode="1")
        else:
            bw = img.point(lambda p: 255 if p < 155 else 0, mode="1")
        bbox = bw.getbbox()
        if not bbox:
            return 8, 8, packbits_encode(b"\x00" * 8), font_size, len(lines), False
        left, top, right, bottom = bbox
        right = min(right + 2, max_w)
        bottom_pad = bottom + 2
        if bottom_pad - top <= max_h:
            cropped = bw.crop((left, top, right, bottom_pad))
            w, h = cropped.size
            stride = (w + 7) // 8
            raw = bytearray(stride * h)
            px = cropped.load()
            for row in range(h):
                for col in range(w):
                    if px[col, row]:
                        raw[row * stride + (col >> 3)] |= (0x80 >> (col & 7))
            return w, h, packbits_encode(bytes(raw)), font_size, len(lines), False
        chosen = (bw, left, top, right, bottom_pad, font_size, len(lines))

    # Fallback: smallest size, scale down gently only if taller than max_h
    if chosen is not None:
        bw, left, top, right, bottom_pad, font_size, nlines = chosen
        cropped = bw.crop((left, top, right, bottom_pad))
        if cropped.size[1] > max_h:
            scale = max_h / float(cropped.size[1])
            nw = max(8, int(round(cropped.size[0] * scale)))
            cropped = cropped.resize((nw, max_h), Image.Resampling.NEAREST)
        w, h = cropped.size
        stride = (w + 7) // 8
        raw = bytearray(stride * h)
        px = cropped.load()
        for row in range(h):
            for col in range(w):
                if px[col, row]:
                    raw[row * stride + (col >> 3)] |= (0x80 >> (col & 7))
        return w, h, packbits_encode(bytes(raw)), font_size, nlines, True

    return 8, 8, packbits_encode(b"\x00" * 8), sizes[-1], 0, True


def build_german_tsv():
    out_path = DATA_DIR / "de_en.tsv"
    with open(out_path, "w", encoding="utf-8") as f:
        for art, word, pos, eng, ex_de, ex_en in GERMAN_WORDS:
            f.write(f"{art}\t{word}\t{pos}\t{eng}\t{ex_de}\t{ex_en}\n")
        big = Path(__file__).resolve().parent / "german_big.tsv"
        if big.exists():
            curated = {w for _, w, *_ in GERMAN_WORDS}
            n = 0
            for line in big.read_text(encoding="utf-8").splitlines():
                if line.split("\t")[1] not in curated:
                    f.write(line + "\n"); n += 1
            print(f"[OK] merged {n} words from german_big.tsv")
    print(f"[OK] Wrote {len(GERMAN_WORDS)} German words -> {out_path} ({out_path.stat().st_size} bytes)")


def build_gita_pack(gita_json_path=None):
    font_path = find_devanagari_font()
    print(f"[INFO] Using Devanagari font: {font_path} (raqm={features.check('raqm')})")

    verses = []
    default_full = Path(__file__).resolve().parent / "gita_full.json"
    if not gita_json_path and default_full.exists():
        gita_json_path = str(default_full)
    if gita_json_path:
        with open(gita_json_path, "r", encoding="utf-8") as f:
            raw = json.load(f)
        for item in raw:
            verses.append((
                int(item["chapter"]),
                int(item["verse"]),
                str(item["devanagari"]),
                str(item.get("iast", "")),
                str(item["meaning"]),
            ))
    else:
        verses = DEFAULT_GITA_VERSES

    records = []
    scaled_full = 0
    scaled_mini = 0
    min_mini_sz = 99
    min_full_sz = 99
    for ch, vs, deva, iast, meaning in verses:
        # Full Gita view: 532px wide, 120px max tall (centered in full-width 572px frame)
        fw, fh, f_rle, fsz, _, f_scaled = render_devanagari_fit(
            deva, font_path, (26, 24, 22, 20, 18, 16, 14), 532, 120
        )
        if f_scaled:
            scaled_full += 1
        min_full_sz = min(min_full_sz, fsz)

        # Home Screen Gita card: 2-line Sanskrit verse, no | / || / । / ॥ or verse numbers, perfectly centered in 320x102
        home_deva = re.sub(r"[|।॥]+\s*[^\s|।॥]*\s*[|।॥]+\s*$", "", deva.strip())
        home_deva = re.sub(r"[|।॥]+", " ", home_deva)
        home_lines = [re.sub(r"\s+", " ", ln).strip() for ln in home_deva.splitlines() if ln.strip()]
        if len(home_lines) > 2:
            home_lines = home_lines[-2:]
        home_deva = "\n".join(home_lines)
        mw, mh, m_rle, msz, _, m_scaled = render_devanagari_fit(
            home_deva, font_path, (26, 24, 22, 20, 18, 16, 14), 320, 102, center_lines=True
        )
        if m_scaled:
            scaled_mini += 1
        min_mini_sz = min(min_mini_sz, msz)
        if m_scaled or f_scaled:
            print(f"[WARN] Scaled BG {ch}.{vs}: full={fw}x{fh}@{fsz} (scaled={f_scaled}), mini={mw}x{mh}@{msz} (scaled={m_scaled})")

        iast_b = iast.encode("utf-8")[:240]
        mean_b = meaning.encode("utf-8")[:360]

        rec = struct.pack(
            "<HHIHHIHH",
            fw, fh, len(f_rle),
            mw, mh, len(m_rle),
            len(iast_b), len(mean_b)
        ) + f_rle + m_rle + iast_b + mean_b
        records.append((ch, vs, rec))

    out_path = DATA_DIR / "gita_pack.bin"
    header_size = 12
    index_entry_size = 8  # ch(u8), vs(u8), pad(u16), offset(u32)
    index_offset = header_size
    data_offset = index_offset + len(records) * index_entry_size

    with open(out_path, "wb") as f:
        f.write(struct.pack("<4sHHI", b"GITA", 1, len(records), index_offset))
        cur_off = data_offset
        for ch, vs, rec in records:
            f.write(struct.pack("<BBHI", ch, vs, 0, cur_off))
            cur_off += len(rec)
        for _, _, rec in records:
            f.write(rec)

    print(f"[OK] Wrote {len(records)} Bhagavad Gita verses -> {out_path} ({out_path.stat().st_size} bytes)")


def dither_to_s6(img: Image.Image, out_path: Path):
    """Resize/crop to 600x400 and Floyd-Steinberg dither to 4-bit Spectra 6 .s6 format."""
    img = img.convert("RGB").resize((600, 400), Image.Resampling.LANCZOS)
    w, h = img.size
    buf = [[list(img.getpixel((x, y))) for x in range(w)] for y in range(h)]
    indices = bytearray(w * h)

    for y in range(h):
        row = buf[y]
        for x in range(w):
            r, g, b = row[x]
            best_i = 0
            best_d = 1e12
            for idx, (pr, pg, pb) in enumerate(S6_RGB):
                dr = r - pr
                dg = g - pg
                db = b - pb
                d = dr * dr * 0.30 + dg * dg * 0.59 + db * db * 0.11
                if d < best_d:
                    best_d = d
                    best_i = idx
            indices[y * w + x] = best_i
            pr, pg, pb = S6_RGB[best_i]
            er, eg, eb = r - pr, g - pg, b - pb
            if x + 1 < w:
                p = row[x + 1]
                p[0] = min(255, max(0, p[0] + er * 7 / 16))
                p[1] = min(255, max(0, p[1] + eg * 7 / 16))
                p[2] = min(255, max(0, p[2] + eb * 7 / 16))
            if y + 1 < h:
                nrow = buf[y + 1]
                if x > 0:
                    p = nrow[x - 1]
                    p[0] = min(255, max(0, p[0] + er * 3 / 16))
                    p[1] = min(255, max(0, p[1] + eg * 3 / 16))
                    p[2] = min(255, max(0, p[2] + eb * 3 / 16))
                p = nrow[x]
                p[0] = min(255, max(0, p[0] + er * 5 / 16))
                p[1] = min(255, max(0, p[1] + eg * 5 / 16))
                p[2] = min(255, max(0, p[2] + eb * 5 / 16))
                if x + 1 < w:
                    p = nrow[x + 1]
                    p[0] = min(255, max(0, p[0] + er * 1 / 16))
                    p[1] = min(255, max(0, p[1] + eg * 1 / 16))
                    p[2] = min(255, max(0, p[2] + eb * 1 / 16))

    packed = bytearray((w * h) // 2)
    for i in range(0, w * h, 2):
        packed[i >> 1] = ((indices[i] & 0x0F) << 4) | (indices[i + 1] & 0x0F)

    with open(out_path, "wb") as f:
        f.write(struct.pack("<4sHHBBH", b"S6IM", w, h, 4, 0, 0))
        f.write(packed)
    print(f"[OK] Wrote Spectra 6 photo -> {out_path} ({out_path.stat().st_size} bytes)")


def build_sample_photos():
    # 1. Minimalist Sunrise over Mountains (bold Spectra 6 art)
    img = Image.new("RGB", (600, 400), (255, 255, 255))
    draw = ImageDraw.Draw(img)
    # Sky gradient (white -> soft yellow -> blue zenith)
    for y in range(250):
        t = y / 250.0
        r = int(35 + 220 * t)
        g = int(85 + 160 * t)
        b = int(215 - 140 * t)
        draw.line([(0, y), (600, y)], fill=(r, g, b))
    # Sun disc
    draw.ellipse([235, 95, 365, 225], fill=(255, 225, 0), outline=(210, 25, 25), width=4)
    # Distant mountains (blue)
    draw.polygon([(0, 270), (110, 175), (235, 255), (360, 160), (495, 240), (600, 185), (600, 400), (0, 400)], fill=(25, 70, 200))
    # Foreground hills (green)
    draw.polygon([(0, 310), (160, 240), (310, 305), (460, 235), (600, 290), (600, 400), (0, 400)], fill=(25, 145, 55))
    # River reflection (yellow/white/blue)
    draw.polygon([(275, 295), (325, 295), (390, 400), (210, 400)], fill=(255, 255, 255))
    for y in range(305, 395, 10):
        w = int(20 + (y - 300) * 0.55)
        draw.line([(300 - w, y), (300 + w, y)], fill=(255, 220, 0), width=3)
    # Crisp frame border
    draw.rectangle([10, 10, 589, 389], outline=(0, 0, 0), width=4)
    dither_to_s6(img, PHOTOS_DIR / "sunrise.s6")

    # 2. Geometric Lotus Mandala (sharp flat Spectra 6 colors)
    img2 = Image.new("RGB", (600, 400), (255, 255, 255))
    d2 = ImageDraw.Draw(img2)
    cx, cy = 300, 200
    colors = [(20, 65, 210), (25, 145, 55), (210, 25, 25), (255, 225, 0)]
    for ring, radius in enumerate([168, 130, 92, 54]):
        petals = 12
        col = colors[ring % len(colors)]
        for k in range(petals):
            ang = math.radians(k * (360 / petals) + ring * 15)
            px = cx + int(math.cos(ang) * radius * 0.72)
            py = cy + int(math.sin(ang) * radius * 0.72)
            pr = int(radius * 0.34)
            d2.ellipse([px - pr, py - pr, px + pr, py + pr], fill=col, outline=(0, 0, 0), width=2)
    d2.ellipse([cx - 26, cy - 26, cx + 26, cy + 26], fill=(255, 225, 0), outline=(0, 0, 0), width=3)
    d2.rectangle([14, 14, 585, 385], outline=(20, 65, 210), width=4)
    d2.rectangle([22, 22, 577, 377], outline=(0, 0, 0), width=2)
    dither_to_s6(img2, PHOTOS_DIR / "mandala.s6")


def main():
    parser = argparse.ArgumentParser(description="Build offline LittleFS assets for M5Paper Color Desk")
    parser.add_argument("--gita-json", help="Optional JSON file containing full Bhagavad Gita verses")
    args = parser.parse_args()

    DATA_DIR.mkdir(parents=True, exist_ok=True)
    PHOTOS_DIR.mkdir(parents=True, exist_ok=True)

    build_german_tsv()
    build_gita_pack(args.gita_json)
    build_sample_photos()
    print("[DONE] All LittleFS assets generated successfully.")


if __name__ == "__main__":
    main()
