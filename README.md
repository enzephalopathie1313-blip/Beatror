# BeatFlip

VST3-плагин для FL Studio (Windows/macOS): загружаешь семпл, жмёшь **Generate** и получаешь готовый бит на 16/32/64 такта, собранный из нарезки семпла (секции A/B/C) с синтезированными ударными.

## Возможности
- Загрузка wav / mp3 / aiff / flac / ogg (кнопкой или перетаскиванием файла на окно).
- Автоопределение темпа, долей и первой доли такта.
- Режим **Beat**: семпл звучит прямыми лупами по 1, 2 или 4 такта. Режим **Chops**: семпл перекроен в стиле MPC (повторы, перестановки долей, заимствования соседних долей).
- **DRUMS**: Kit (8 синтезированных китов) / Break (более плотный брейкбит) / Off.
- **BPM**: Auto (темп семпла) или фиксированное значение (varispeed: тон меняется вместе с темпом).
- **VARIATION**: стоп-эффекты, статтеры, обрывы и сбивки на каждом 4-м или 8-м такте.
- **SECTIONS**: ABAC, AABA, ABAB, ABCA, AABB, A или Auto.
- Стемы **Beat / No drums / Chops / Chops MIDI**: клик — прослушать, перетаскивание — бросить файл в плейлист или Channel Rack FL Studio. В WAV записан темп (acid chunk), в Chops.wav — маркеры нарезки. MIDI: нота C5 = чоп 1, C#5 = чоп 2 и т.д.
- История генераций по семплам, избранное, поиск. Клик по записи восстанавливает бит (генерация детерминирована по seed).
- Состояние сохраняется в проекте FL Studio.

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
