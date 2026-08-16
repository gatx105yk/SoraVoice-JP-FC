# Credits / クレジットとお礼

先人が公開してくれたコードとデータが無ければ、日本語版で声を鳴らすことはできませんでした。
作者の皆さんに感謝します。
Without the code and data those before us made public, the Japanese release would never have spoken.
Thank you to all of them.

| Who | What | License |
|---|---|---|
| **ZhenjianYang** | [SoraVoice (Lite)](https://github.com/ZhenjianYang/SoraVoice) — 土台の全て / everything here is built on it | GPLv3 |
| **ZhenjianYang** | [SoraVoiceScripts](https://github.com/ZhenjianYang/SoraVoiceScripts) — 照合の正解表として使用（中身は配布しない）/ used as reference, not distributed | — |
| **Ouroboros**（原作 / original）, ZhenjianYang（フォーク / fork） | [EDDecompiler](https://github.com/Ouroboros/EDDecompiler) — scena の逆コンパイル・再コンパイル / scenario decompile & recompile | per its notice |
| **Kyuuhachi / Aureole Suite** | [Falcompress](https://github.com/Aureole-Suite/Falcompress) — Falcom 圧縮の参照実装。`tools\svkit` の伸長部はこれを写した / reference for the decompressor in `tools\svkit` | MIT / Apache-2.0 |
| **中国語版ボイスパッチの作者の皆さん / the Chinese voice-patch authors** | 配置の出発点と、機械照合の正解表になった声ID割り当て / the starting placement and the voice-ID assignments used for mechanical verification | — |
| **Chuyu-Team** | [YY-Thunks](https://github.com/Chuyu-Team/YY-Thunks) — Windows XP で動くビルド / XP-capable builds | MIT |
| **SYSTRAN** | [faster-whisper](https://github.com/SYSTRAN/faster-whisper) — 音声認識による全数検証（配布物には含まない）/ ASR used for verification, not shipped | MIT |
| **日本ファルコム / Nihon Falcom** | 原作。ゲームデータ・音声はすべて同社の著作物で、ここには含まない / the game; all game data and voice files are theirs and are not included | — |

## On the use of AI / AI の利用について
The analysis, code, verification tooling and documents were produced together with **Claude (Anthropic)**
via Claude Code, and checked against real hardware, the bytes the game loads, and a third party's placement.
解析・プログラム・検証ツール・文書は Anthropic の Claude（Claude Code）と一緒に作り、実機・実バイト・
第三者の配置との突き合わせで確かめました。
