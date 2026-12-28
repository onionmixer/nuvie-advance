# nuvie-advance

**Ultima VI: The False Prophet** on today's computers, closer to the original and in more than one language.

[한국어 안내](#한국어)

nuvie-advance is a fork of [Nuvie](https://github.com/nuvie/nuvie), an open source engine for Origin's Ultima VI. It starts from
the last `master` of Nuvie (`759cc0c3`).

* **Closer to the original.** The DOS version's own program was studied, and Nuvie's behaviour was changed to match it: conversations,
  combat, spells, objects, schedules, the screen. The original's own bugs are kept too.
* **Other languages.** Conversations, books, spells, menus, the opening and the ending can be shown in another language, and
  conversations typed in it. **Korean** is included, with its own font and input method; the desktop's input method is not needed.

Only Ultima VI is worked on. The code for Martian Dreams and Savage Empire is still Nuvie's, and is not tested here.

**You need the data files of the original game.** They are not part of this repository.

## Building

Built and tested on Linux. CMake, a C++11 compiler and the SDL2 development files are needed
(on Debian and Ubuntu: `sudo apt install cmake g++ libsdl2-dev`).

```
git clone https://github.com/onionmixer/nuvie-advance.git
cd nuvie-advance
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Running

Copy `nuvie.cfg.sample` to `~/.nuvierc` and set these in it (`config/ultima6/language` is `<language>` inside `<ultima6>`):

| Key | Value |
|---|---|
| `config/datadir` | the `data` folder of this repository |
| `config/ultima6/gamedir` | the folder with the original game's files |
| `config/ultima6/language` | `en`, or `ko` for Korean |
| `config/ultima6/language_font` | the font of that language, a file in `data/lang/<language>`: `font16.dat` (16 x 16, also when not set) or `font8.dat` (8 x 8). 16 x 16 needs `scale_factor` 2 or more and the `Point` scaler |
| `config/input/input_method_toggle` | the key that switches between English letters and the language's own; Shift+Space when not set |

```
build/nuvie u6
```

The other settings, the keys and the scalers are described in [Nuvie's own README](README.nuvie.md).

## The Korean translation

The translation has a repository of its own: [nuvie-advance-u6_translation](https://github.com/onionmixer/nuvie-advance-u6_translation). It holds the conversations
beside the original English, the glossary and the notes on each character's way of speaking. The game does not need it: what the game
reads is already in `data/lang/ko`. Please report mistakes in the translation there, and problems of the game here.

## 한국어

Ultima VI를 원본에 더 가깝게, 그리고 한국어로 즐길 수 있게 만든 [Nuvie](https://github.com/nuvie/nuvie) 포크입니다.

* **원본에 가깝게**: DOS판 프로그램을 분석해 대화, 전투, 주문, 물건, 인물의 일정, 화면이 원본과 같게 움직이도록 고쳤습니다. 원본에 있던 버그도 그대로 살렸습니다.
* **한국어**: 대화, 책, 주문, 메뉴, 시작과 끝 장면이 한국어로 나옵니다. 대화할 때 한글로 입력할 수 있고, 입력기는 게임에 들어 있어 따로 설정할 필요가 없습니다.

**원본 게임의 데이터 파일이 따로 필요합니다.** 이 저장소에는 들어 있지 않습니다.

1. 위의 [Building](#building)대로 빌드합니다. 리눅스에서 만들고 시험했습니다.
2. `nuvie.cfg.sample`을 `~/.nuvierc`로 복사하고 다음을 고칩니다.
   * `<datadir>`: 이 저장소의 `data` 폴더
   * `<ultima6>` 안의 `<gamedir>`: 원본 게임 파일이 있는 폴더
   * `<ultima6>` 안의 `<language>`: `ko`
3. `build/nuvie u6`로 시작합니다.

한글 글꼴은 `<ultima6>` 안의 `<language_font>`로 고릅니다: `font16.dat`(16×16, 기본) 또는 `font8.dat`(8×8). 16×16은 `scale_factor`가 2 이상이고
`scale_method`가 `Point`일 때 나옵니다.

한/영 전환은 Shift+Space입니다. 설정의 `config/input/input_method_toggle`로 바꿀 수 있습니다.

**번역**은 [nuvie-advance-u6_translation](https://github.com/onionmixer/nuvie-advance-u6_translation) 저장소에서 따로 관리합니다. 게임에 필요한 글은 이미 `data/lang/ko`에
들어 있으므로 따로 받지 않아도 됩니다. 틀린 번역은 그 저장소에, 게임의 문제는 이 저장소에 알려 주세요.

## Licences

* Nuvie and the changes made here: GNU General Public License, version 2 or later ([COPYING](COPYING)). Nuvie's authors: [AUTHORS](AUTHORS).
* The Korean fonts are made from [Galmuri](https://github.com/quiple/galmuri) (8 x 8) and [Neo둥근모](https://github.com/neodgm/neodgm) (16 x 16): SIL Open Font License 1.1 ([licence](data/lang/ko/LICENSE.txt)).
* [libhangul](https://github.com/libhangul/libhangul): GNU LGPL 2.1 or later ([licence](input/libhangul/COPYING)).

Ultima is a trademark of its owner. This project is not connected with the owner or with the authors of Nuvie.
