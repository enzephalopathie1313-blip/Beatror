# BeatFlip

VST3-плагин для FL Studio (Windows/macOS): загружаешь семпл, жмёшь **Generate** и получаешь готовый бит на 16/32/64 такта, собранный из нарезки семпла (секции A/B/C) с синтезированными ударными.

## Возможности (v0.3)
- Загрузка wav / mp3 / aiff / flac / ogg (кнопкой или перетаскиванием файла на окно).
- Автоопределение темпа, долей и первой доли такта.
- **BEAT / CHOPS**: прямые лупы семпла или перекройка в стиле MPC.
- **Generate** (Enter): новый бит. **Mutate** (M): шаг в сторону от текущего бита. **New drums** (D): только новые ударные. **New chops** (C): только новая нарезка семпла.
- **DRUMS**: Kit (8 синтезированных китов) / Brk (брейкбит) / Off. **GROOVE**: Auto / Straight / Swing / Lazy / Drunk.
- **BPM**: AUTO (темп семпла), HOST (темп проекта FL Studio) или число (varispeed).
- **LOOP**, **VARIATION** (сбивки на 4-м или 8-м такте), **FORM** (ABAC, AABA, ABAB, ABCA, AABB, ABCD, A), **LENGTH** 16/32/64, стерео/моно.
- **AI STEMS** (новое в 0.3): нейросеть Demucs v4 внутри плагина делит семпл на drums / bass / other / vocals, офлайн на процессоре, один раз на семпл с кэшем. **SOURCE**: AUTO / FULL / NO DRUMS / MELODY / VOCALS. **Кит 09 SAMPLE** — one-shot-ы, вырезанные из собственных барабанов семпла. Модель (84 МБ, MIT) лежит внутри `BeatFlip.vst3`; если её нет, плагин предложит скачать.
- **TASTE** (новое в 0.3): плагин учится на звёздах ♥ (L), NOPE ✕ (N), перетаскиваниях в FL, пропусках и пере-роллах и чаще предлагает то, что нравится. Ручка силы влияния, список выученного, сброс.
- **LAB — экспериментальное**: Reverse, Stutter, Pitch, Grain, Tape stop, Crush, Wobble, Drum chaos. Кнопка Dice ставит случайный набор, Zero сбрасывает всё.
- **LIVE**: изменения настроек и ручек LAB перерендериваются сразу, с теми же seed. **SYNC**: воспроизведение следует транспорту FL Studio.
- Фейдер **DRUMS**: громкость ударных в реальном времени (применяется и к перетаскиваемому Beat.wav).
- Стемы **Beat / No drums / Drums / Chops / Chops MIDI / Drums MIDI**: клик — прослушать, перетаскивание — бросить в FL Studio. **Export** сохраняет все 6 файлов в папку. В WAV записан темп, в Chops.wav — маркеры нарезки. Drums MIDI использует ноты GM: 36, 38, 42, 46, 37.
- История генераций с памятью новизны: плагин старается не брать куски, которые уже были использованы. Есть избранное и поиск. Состояние сохраняется в проекте.

Как устроена генерация, грув и выбор паттернов, насколько биты похожи друг на друга и что нужно для «инновационной» версии: [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md).

Файлы для перетаскивания и экспорта пишутся в `Документы/BeatFlip/<имя семпла>/` (папку можно поменять в Settings).

## Сборка под Windows
Нужны: Visual Studio 2022 (компонент «Разработка классических приложений на C++»), CMake ≥ 3.22, Git.

```bat
git clone <этот репозиторий> beatflip
cd beatflip
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target BeatFlip_VST3
```
JUCE 8.0.9 скачивается автоматически. Результат: `build\BeatFlip_artefacts\Release\VST3\BeatFlip.vst3`.

Либо через GitHub Actions: после push во вкладке **Actions** появится артефакт `BeatFlip-Windows-VST3`.

## Установка в FL Studio
1. Скопировать папку `BeatFlip.vst3` в `C:\Program Files\Common Files\VST3\`.
2. FL Studio → Options → Manage plugins → **Find plugins**.
3. Добавить BeatFlip как генератор (Channel Rack → «+» → BeatFlip).

## Тестовая утилита (без DAW)
```
cmake -B build -DBEATFLIP_BUILD_CLI=ON && cmake --build build --target BeatFlipCli
BeatFlipCli run sample.mp3 out 42 beat
```

## Сторонние компоненты
- [JUCE](https://juce.com) 8 — AGPLv3 / коммерческая лицензия.
- [demucs.cpp](https://github.com/sevagh/demucs.cpp) — MIT, исходники в `third_party/demucs.cpp` (с небольшим патчем для путей Windows).
- [Eigen](https://eigen.tuxfamily.org) — MPL2, скачивается при сборке.
- Веса Demucs v4 htdemucs (Meta) — MIT, файл `ggml-model-htdemucs-4s-f16.bin` с [Hugging Face](https://huggingface.co/datasets/Retrobear/demucs.cpp).
