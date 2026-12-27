# DX404 Clone — сэмплер в стиле SP-404 (VST3 для FL Studio)

Собран по видео и скриншотам закрытого плагина DX-404. Это НЕ оригинальный код — только функциональный аналог.

## Самый простой способ: сборка в облаке GitHub (без установки Visual Studio)
1. Создайте бесплатный аккаунт на github.com и новый репозиторий (Public или Private).
2. Загрузите в него все файлы проекта вместе с папкой .github (Add file -> Upload files).
3. Вкладка Actions -> «Build DX404 Clone» -> Run workflow. Через 10-15 минут в разделе Artifacts
   появится DX404Clone-Windows-VST3 (для Mac — DX404Clone-macOS-VST3). Скачайте архив.
4. Распакуйте и положите папку «DX404 Clone.vst3» в C:\Program Files\Common Files\VST3\
5. Если сборка упала, откройте красный шаг в Actions и пришлите текст ошибки.

## Сборка (Windows, локально)
1. Установите: Visual Studio 2022 (нагрузка «Разработка классических приложений на C++»), CMake, Git.
2. В папке проекта:
       cmake -B build -G "Visual Studio 17 2022"
       cmake --build build --config Release
   (JUCE скачается сам, нужен интернет.)
3. Готовый файл: build/DX404Clone_artefacts/Release/VST3/DX404 Clone.vst3
   Скопируйте его в C:\Program Files\Common Files\VST3\
4. FL Studio: Options → Manage plugins → Find installed plugins. Плагин появится в Generators.

## Сборка (macOS)
    cmake -B build -G Xcode
    cmake --build build --config Release
Копируется в ~/Library/Audio/Plug-Ins/VST3/ автоматически.

## Управление
- Перетащите аудиофайл на пад — он загрузится в этот пад. Либо выберите пад и нажмите LOAD SAMPLE.
- Пады 1–12 = MIDI-ноты 36–47 (в пиано-ролле FL это C3–B3). KEY BIND / MIDI LEARN меняет базовую ноту.
- Банки A–J: пять кнопок, повторное нажатие переключает A↔F, B↔G и т.д.
- FUNC включает вторые функции падов (подписи под падами): COPY, SWAP PADS, LOAD SAMPLE, TRIM SILENCE,
  CHROMATIC, 12 VELOCITY, FX LIMIT, MIDI LEARN, HOST BPM, FULL RANGE, CHOKE GROUP.
  COPY/SWAP: нажмите функцию, затем целевой пад.
- Ручки: VOLUME, CTRL 1–3 — значение зависит от выбранного эффекта.
  START/END LEVEL: ручки 1–3 правят начало, конец и громкость семпла.
  TIME/BPM: ручка 1 — скорость, ручка 2 — BPM семпла (нужен для HOST BPM-синхронизации).
- MARK: во время воспроизведения пада ставит начало семпла, правый клик — конец.
- REC пишет вход плагина, RESAMPLE пишет собственный выход. Повторное нажатие или MARK останавливает запись.
- PITCH / TIME (в режиме FUNC): вместе с HOST BPM меняет темп семпла БЕЗ смены высоты (гранулярный time-stretch).
  HOST BPM нужен BPM семпла: он берётся из имени файла («loop_120bpm.wav»), либо TAP TEMPO, либо TIME/BPM.
- START/END LEVEL и TIME/BPM показывают на дисплее форму волны с маркерами начала/конца и playhead.
- TAP TEMPO задаёт BPM текущего семпла, правый клик — стоп всех голосов.
- Эффекты: FILTER+DRIVE, VOICE TRANS, DELAY, ISOLATOR, DJFX LOOPER, MFX (список из 24 справа — клик по строке).
