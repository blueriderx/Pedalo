# Pedalo

[한국어](#한국어) · [English](#english)

## 한국어

기타리스트를 위한 이펙트 호스트(Windows, macOS). NAM(Neural Amp Modeler) 모델, 캐비닛 IR, VST3 이펙트를 한 체인에서 자유로운 순서로 씁니다.

![Pedalo 메인 화면](docs/main-ko.png)

| 녹음 타임라인 | 리듬 |
| --- | --- |
| ![녹음 타임라인](docs/recording-ko.png) | ![리듬](docs/rhythm-ko.png) |

### 다운로드

**[GitHub Releases](https://github.com/blueriderx/Pedalo/releases/latest)** 에서 받습니다. 설치 방법은 릴리스 노트에 있습니다.

| 파일 | 용도 |
| --- | --- |
| `Pedalo-<버전>-Setup.exe` | Windows 10 1809 이상(64비트) |
| `Pedalo-<버전>.dmg` | macOS 12 이상(Apple Silicon, Intel) |
| `Pedalo-<버전>-unsigned.ipa` | iPhone·iPad, iOS 15 이상. **미리보기**, 서명이 없어 직접 서명해야 설치됩니다. |
| `Pedalo-<버전>.apk` | Android 7.0 이상(arm64). **미리보기**, 디버그 키로 서명했습니다. |

0.3.4는 Windows용만 있습니다. macOS, iPhone·iPad, Android용은 [0.3.3](https://github.com/blueriderx/Pedalo/releases/tag/v0.3.3)에서 받으세요.

Windows용은 0.3.3부터 시작할 때 새 버전을 확인합니다. 아래쪽 바의 `업데이트`를 누르면 내려받아 크기와 SHA-256을 확인한 뒤 설치하고 앱을 다시 엽니다. 확인은 `정보`에서 끌 수 있습니다.

미리보기는 시뮬레이터와 에뮬레이터에서만 확인했고 실제 기기에서는 아직 실행해 보지 않았습니다. 플러그인(VST3, Audio Unit)은 쓸 수 없습니다.

### 기능

- **NAM**: `.nam` 모델(A1, A2, LSTM 등). 장치 샘플레이트가 모델과 다르면 자동 리샘플링. 작은 모델이 함께 든 A2 파일은 `오디오 설정`의 `NAM A2 LIGHT`로 CPU를 덜 쓰게 할 수 있음
- **캐비닛 IR**: WAV, AIFF, FLAC, 모노/스테레오, 최대 2초. 주파수 응답 표시, 로우컷/하이컷
- **VST3 이펙트**: 별도 프로세스에서 실제로 불러와 보며 스캔하므로, 죽는 플러그인은 앱에 영향 없이 제외됨
- **기본 앰프와 캐비닛**: 파일 없이 바로 소리가 나는 [앰프 7종과 캐비닛 9종](#기본-앰프와-캐비닛)
- **실물 같은 장비 그림**: 페달 28종, 앰프 7종, 캐비닛 9종과 노이즈 게이트, EQ, NAM, IR을 3D로 만들어 렌더링. 바탕이 된 실제 페달과 앰프를 알아볼 수 있게 색과 형태를 잡았고(로고와 상표는 넣지 않음), 추가 메뉴와 툴팁에 그 이름이 나옴. 노브가 돌아가고, 풋스위치나 토글을 누르면 켜지고 꺼짐. A/B 갈래 안에서는 낮은 카드로 표시
- **확대·축소**: 블록을 50~200%로 보거나 체인 전체를 한눈에 보기
- **내장 블록**: 잡음에 스스로 맞추는 [노이즈 게이트](#노이즈-게이트-학습), EQ, 그리고 회로가 공개된 유명 페달을 바탕으로 만든 [이펙터 28종](#내장-이펙터)
- **A/B 두 갈래**: 체인 한 곳을 두 줄로 나눠 듀얼 앰프, IR 블렌드, 원음 섞기. 비율, 갈래별 볼륨, 팬, 위상 반전. 두 갈래의 지연 차이는 자동으로 맞춤
- **VST 노브를 카드에**: 자주 쓰는 파라미터를 8개까지 골라 편집 창 없이 카드에서 돌림
- **장면 4개**: 프리셋 하나 안에서 블록 켜짐과 노브 값을 통째로 바꿈. 소리가 끊기지 않고, 풋스위치로도 바꿈
- **자동 레벨과 리미터**: 연주하는 동안 재서 프리셋끼리 크기를 맞추고, 마지막에 깨지는 것을 막음
- **자동 대기**: 한동안 연주하지 않으면 블록을 쉬게 해 CPU를 아끼고, 치는 순간 돌아옴
- **곡 순서**: 공연 순서대로 프리셋과 장면을 늘어놓고 이전/다음이나 MIDI로 넘김
- **백업과 복원**: 프리셋, 곡 순서, 설정을 zip 하나로 (Windows, macOS)
- **[플러그인 패키지](#플러그인-패키지)**: 자유롭게 배포할 수 있는 플러그인 13종이 설치 파일에 들어 있고, 7종은 앱에서 눌러 설치 (Windows)
- **MIDI 풋스위치와 페달**: 프리셋 전환, 장면, 익스프레션 페달로 노브 움직이기, 블록 켜기/끄기, 튜너, 음소거, 루퍼, 백킹트랙, 리듬, 녹음. 밟아서 지정(CC, Note, PC)
- **[연습](#연습)**: 메트로놈과 드럼머신, 백킹트랙(템포·키 찾기, 느리게, 키 바꾸기, 구간 반복), 루퍼, 녹음. Windows와 macOS에서는 곡을 트랙으로 나눠 기타만 끄기
- **튜너**, 템포, 입출력 미터, 왕복 지연과 CPU 표시
- **한국어와 영어**: Windows/macOS 표시 언어가 한국어면 한국어, 그 외에는 영어. `정보`에서 바꾸면 바로 적용됨
- **프리셋**: 클린부터 하이게인, 듀얼 앰프까지 기본 프리셋 14개. 새 프리셋이 전부 준비될 때까지 이전 소리가 유지됨
- Windows: ASIO, WASAPI, DirectSound / macOS: CoreAudio, Audio Unit 이펙트

> macOS 버전은 Apple Silicon 맥에서만 확인했고, Intel 맥에서는 아직 실행해 보지 않았습니다.

### 사용법

위쪽 버튼은 왼쪽부터 저장, `+ 블록`(블록 추가), 튜너, MIDI, 오디오 설정입니다. 마우스를 올리면 이름이 나오고, 켜진 것은 밑줄로 표시됩니다. 입력, 템포, 출력, 음소거는 아래쪽 바에 있습니다.

1. 처음 실행하면 피드백 방지를 위해 **음소거** 상태로 시작합니다. `오디오 설정`에서 장치(ASIO 권장)와 버퍼를 고른 뒤 아래쪽 바의 빨간 스피커 버튼을 눌러 음소거를 끄세요. 창 아래쪽에 장치에 맞는 버퍼 안내가 나옵니다.
2. `.nam`이나 IR 파일을 창에 끌어다 놓거나 카드의 파일 버튼을 누릅니다. ◀ ▶는 같은 폴더의 이전/다음 파일입니다.
3. `+ 블록` → `VST3 스캔`을 한 번 실행하면 `VST3` 메뉴에 플러그인이 나타납니다. 이미 넣은 VST3, NAM, IR 블록은 블록을 누르면 같은 자리에서 다른 플러그인이나 파일로 바꿀 수 있습니다.
4. 카드를 끌어서 순서를 바꿉니다. 오른쪽 클릭하면 메뉴가 나옵니다. 노브는 더블클릭하면 초기값으로 돌아갑니다.

| 키 | 동작 |
|---|---|
| `T` | 튜너 (켠 동안 출력이 꺼짐) |
| `M` | 음소거 |
| `PageUp` / `PageDown` | 이전 / 다음 프리셋 |
| `Ctrl+S` | 프리셋 저장 |
| `Ctrl+휠`, `Ctrl` `+` / `-` | 블록 확대 / 축소 (창 아래 오른쪽 버튼으로도 됨) |
| `Ctrl+0` | 블록 크기 100% |

설정과 프리셋은 `%APPDATA%\Pedalo`(macOS는 `~/Library/Application Support/Pedalo`)에 저장됩니다. 맥에서는 `Ctrl` 대신 `Cmd`를 씁니다. 환경 변수 `PEDALO_DATA_DIR`로 바꿀 수 있습니다.

#### 노이즈 게이트 학습

노이즈 게이트의 `학습`을 누르고 줄을 막은 채 4초 기다리면, 그때 들린 잡음에 맞춰 `Threshold`가 정해집니다. 첫 1초는 손을 옮길 시간이라 재지 않습니다. 도중에 줄이 울리거나 입력 신호가 없으면 값을 바꾸지 않고 이유를 알려 줍니다. 기타, 픽업, 입력 게인을 바꿨다면 다시 학습하세요. 정해진 값은 `Threshold` 노브로 고칠 수 있고, `저장`을 눌러야 프리셋에 남습니다.

#### 기본 앰프와 캐비닛

처음 실행하면 노이즈 게이트, 앰프, 캐비닛이 놓여 있습니다. 카드의 ◀ ▶나 이름을 눌러 모델을 바꿉니다. `.nam`이나 IR 파일을 이 카드에 끌어다 놓으면 그 자리에 파일이 들어갑니다.

| 앰프 | 바탕이 된 회로 |
|---|---|
| US Clean | Fender Twin Reverb (AB763), 노멀 채널 |
| Tweed Crunch | Fender Bassman 5F6-A, Marshall 1959 |
| British Lead | Marshall JCM800 2203, 미국 판매용 6550 출력관 |
| US Deluxe | Fender Deluxe Reverb (AB763), 리버브와 비브라토 제외 |
| British Plexi | Marshall 1959 Super Lead, 리드 채널, EL34 |
| British Chime | Vox AC30 톱 부스트. 원래 미드 노브가 없고, `Mid` 5가 원래 회로에 해당 |
| Modern Lead | Soldano SLO-100 오버드라이브 채널, 이펙트 루프 제외 |

진공관은 Koren의 식, 톤단은 회로의 부품값으로 계산합니다. 자료에 없는 값은 흔히 쓰는 값으로 채웠고, 위상 반전단과 스피커 부하는 단순화했습니다. `British Lead`와 `Modern Lead`를 뺀 앰프에는 원래 마스터가 없지만 `Master`를 넣었습니다. 실제 앰프를 측정해 비교한 것은 아닙니다. 모노입니다.

캐비닛은 두 종류입니다.

`2x12 Open US`, `2x12 Open UK`, `4x12 Closed Vintage`, `4x12 Closed Modern`은 **실측 IR이 아닙니다**. 저역 공진은 스피커 데이터시트를 따르고, 나머지 응답은 가까이 댄 다이내믹 마이크의 전형적인 모양으로 직접 그린 필터입니다. `Mic Edge`를 올리면 콘 가장자리처럼 어두워집니다. 실제 앰프나 캐비닛과 비교해 측정하지는 않았습니다. 자료 출처는 `src/engine/Amps.cpp`에 있습니다.

`1x12 IR`, `1x15 IR`, `2x10 IR`, `4x12 IR`, `US Modern IR`은 [Guitarix](https://github.com/brummer10/guitarix) 프로젝트의 임펄스 응답입니다(GPL v2 이상, © 2012 Hermann Meyer, Andreas Degert, Pete Shorthose, Steve Poskitt). `US Modern IR`은 원본에서 `mesa`라는 이름입니다. 어떤 캐비닛과 마이크로 어떻게 녹음했는지는 원본에 적혀 있지 않습니다. `Mic Edge`가 처음 값(30 %)일 때 원본 그대로의 음색입니다.

#### 내장 이펙터

`+ 블록`에서 고릅니다. 컴프레서, 와우, 드라이브, 부스트, 옥타버, 피치, 볼륨, 어쿠스틱은 앰프 앞에, 나머지는 체인 끝에 들어갑니다.

| 블록 | 바탕이 된 회로·자료 | 만든 방법 |
|---|---|---|
| 808 Overdrive | Ibanez Tube Screamer TS808 | 클리핑단과 톤단을 부품값대로 계산 |
| Op-Amp Distortion | ProCo RAT | 부품값대로 계산, LM308의 느린 응답 포함 |
| Sustain Fuzz | Electro-Harmonix Big Muff Pi | 트랜지스터단은 단순화, 톤단은 부품값대로 계산 |
| Round Fuzz | Dallas Arbiter Fuzz Face (실리콘) | 트랜지스터 2개를 함께 계산 |
| OTA Compressor | MXR Dyna Comp | 동작 방식과 회복 시간만 회로를 따름 |
| Inductor Wah | Dunlop Cry Baby | 공개된 J. O. Smith의 모델. `Auto`는 연주 세기를 따라 움직임 |
| Four-Stage Phaser | MXR Phase 90 | 올패스 4단. `Feedback`을 끄면 초기형 |
| BBD Chorus | Boss CE-2 | 필터는 부품값대로, 흔들림 폭은 직접 정함 |
| Analog Delay | Boss DM-2 계열 | 반복할수록 어두워짐. 최대 1초, `Note`로 템포에 맞춤 |
| Plate Reverb | Dattorro, *Effect Design Part 1* (1997) | 논문의 구조와 상수 |
| Tremolo | 특정 제품 없음 | 음량 변조 |
| Studio Compressor | Giannoulis 외, *Digital Dynamic Range Compressor Design* (2012) | 논문의 구조. `Blend`로 원음을 섞음 |
| High-Gain Drive | 특정 제품 없음 | 클리핑 3단과 3밴드 EQ. `Tight`는 앞단의 저음을 뺌 |
| BBD Flanger | 특정 제품 없음 | 0.5~10 ms를 오가는 짧은 지연. 범위는 직접 정함 |
| Digital Delay | 특정 제품 없음 | 맑은 반복, 최대 2초. `Note`로 템포에 맞추고 `Ping-Pong`으로 좌우를 오감 |
| Treble Booster | Dallas Rangemaster | 게르마늄 트랜지스터 1개를 부품값대로 계산. 트랜지스터 특성은 직접 맞춤 |
| Transparent Drive | Paul Cochrane Timmy | 부품값대로 계산. `Bass`는 클리핑 앞, `Treble`은 뒤에서 조절 |
| Clean Blend Drive | Klon Centaur | 맑은 경로 2개와 게르마늄 클리핑을 부품값대로 계산 |
| Blues Drive | Boss BD-2 | 필터는 부품값대로, 트랜지스터로 된 증폭단은 단순화. 톤 노브 배선은 추정 |
| Transistor Distortion | Boss DS-1 (1994년 이전) | 트랜지스터단은 단순화, 나머지는 부품값대로 계산 |
| Op-Amp Fuzz | Electro-Harmonix Big Muff (OP앰프판) | 부품값대로 계산 |
| Clean Boost | 특정 제품 없음 | 찌그러짐 없이 최대 24 dB, 저음과 고음 조절 |
| Graphic EQ | 특정 제품 없음 | 100 Hz~6.4 kHz 7밴드, 밴드마다 ±12 dB |
| Acoustic Simulator | 특정 제품 없음 | 픽업의 중음을 빼고 통의 울림을 더하는 필터 |
| Vibrato | 특정 제품 없음 | 음높이를 최대 ±100 cents 흔듦 |
| Poly Octaver | Thuillier, *Real-Time Polyphonic Octave Doubling for the Guitar* (2016)의 방법 | 한 옥타브 아래와 위. 코드도 됨 |
| Pitch Pedal | 특정 제품 없음 | 위아래로 최대 2옥타브. `Position`을 익스프레션 페달에 지정해 씀 |
| Volume Pedal | 특정 제품 없음 | `Position`을 익스프레션 페달에 지정해 씀 |

실제 페달을 측정해 비교한 것은 아닙니다. 드라이브는 모노이고, 지연이 몇 samples 늘어납니다. 제품 이름은 각 소유자의 상표이며, 바탕이 된 회로를 알리려고 적었을 뿐 Pedalo와는 관계가 없습니다. 자료 출처는 `src/engine`의 `Pedals.cpp`, `Drives.cpp`, `Modulation.cpp`, `Pitch.cpp`에 있습니다. 이 블록이 든 프리셋을 이전 버전에서 열면 해당 블록은 빠집니다.

#### A/B 두 갈래

1. `+ 블록` → `A/B 두 갈래로 나누기`를 누르면 마지막 NAM부터 캐비닛 IR까지 A 갈래로 들어가고, 빈 B 갈래와 `A/B Mix` 카드가 생깁니다.
2. 갈래 끝의 `+`를 누르거나, 카드나 파일을 원하는 줄로 끌어다 놓습니다. 비워 둔 갈래는 나누기 전 소리를 그대로 섞습니다.
3. `A/B Mix`에서 비율(`A - B`), 볼륨, 팬을 맞춥니다. 섞었을 때 저음이 빠지면 `Invert B`를 눌러 보세요. 전원 버튼을 끄면 A만 들리며, 풋스위치로도 지정할 수 있습니다.
4. IR 두 개를 섞으려면 갈래마다 IR을 하나씩 넣습니다. 앰프 하나에 IR 두 개를 쓰려면 앰프를 나누는 곳 앞으로 옮깁니다.
5. 한 줄로 되돌리려면 `A/B Mix`의 ✕를 누릅니다.

갈래가 있는 프리셋은 0.1.1 이하 버전에서 열리지 않습니다. 지연은 플러그인이 알려 주는 값으로 맞추므로, 값을 잘못 알려 주는 플러그인은 어긋날 수 있습니다.

#### 연습

체인 왼쪽에 작은 튜너와 리듬이, 아래에 곡 재생 띠가 있습니다(위쪽 `도구` 버튼으로 숨기거나 보임, 휴대폰에는 없음). 각각의 화살표 버튼을 누르면 크게 열립니다. 어느 화면에서든 위쪽 `홈` 버튼을 누르면 체인이 있는 첫 화면으로 돌아가고, 재생과 녹음은 계속됩니다. 튜너와 백킹트랙은 메인 창의 체인 자리에, 리듬은 따로 띄워 두는 창에 열립니다. 위쪽에는 튜너, 리듬, 백킹트랙, 루퍼, 녹음 버튼이 하나씩 있어 각각 바로 엽니다. 닫아도 소리는 계속되고, 켜져 있는 동안 버튼에 표시가 납니다. 작은 튜너는 소리를 끄지 않습니다.

- **리듬**: 메트로놈 9종과 드럼 패턴 13종. 드럼 소리는 코드로 합성합니다. 칸을 눌러 고칠 수 있고(고친 패턴은 저장됨), 카운트인, 탭 템포, N마디마다 빠르기를 올리는 연습이 있습니다.
- **백킹트랙**: wav, aiff, flac, ogg, mp3 파일 1~6개를 한 곡의 트랙으로 재생합니다. 한 곡 15분까지. 음높이를 지킨 채 25~150% 빠르기, ±12반음 키, 파형 아래 막대를 끌어 위치 이동, 파형에서 끌거나 A/B로 구간 반복, 트랙별 볼륨·음소거·솔로, 믹스 내보내기. 곡을 열면 템포(BPM)와 키를 찾아 보여 주고, 빠르기와 키를 바꾸면 함께 바뀝니다. `템포 쓰기`로 리듬과 딜레이를 곡에 맞출 수 있습니다. 추정값이라 템포가 절반이나 두 배로 나올 수 있으며, 같은 메뉴에서 고칩니다. 분석은 기기 안에서만 합니다.
- **트랙 분리**(Windows, macOS): 곡을 드럼, 베이스, 기타, 보컬, 피아노, 그 밖의 소리로 나누고 기타를 꺼 둡니다. [Demucs](https://github.com/sevagh/demucs.cpp)의 `htdemucs_6s` 모델(약 55MB)을 씁니다. 모델은 앱에 들어 있지 않으며, 처음 쓸 때 안내를 보고 `내려받기`를 누르면 Hugging Face에서 한 번 받습니다. 모델 제작자는 학습 자료 일부가 연구용이어서 가중치의 라이선스가 불분명하다고 밝혔습니다. 몇 분 걸리고, 느린 컴퓨터에서는 곡 길이보다 오래 걸립니다.
- **루퍼**: 최대 2분. 누를 때마다 녹음, 재생, 겹쳐 녹음. 마지막 겹쳐 녹음 되돌리기. 리듬이 켜져 있으면 첫 녹음을 마디에 맞춥니다.
- **녹음**: 폴더 하나에 `Guitar.wav`(이펙트를 거친 소리), `DI.wav`(이펙트 전 입력), 반주가 있으면 `Backing.wav`, 멈춘 뒤 `Mix.wav`를 24비트로 저장합니다. 위치는 음악 폴더의 `Pedalo`, iPhone·iPad는 파일 앱의 `Pedalo › Recordings`, Android는 문서 폴더의 `Pedalo`. 기타는 왕복 지연만큼 당겨 반주와 맞춥니다. 타임라인에는 기타 레인 두 개와 백킹트랙이 있습니다. 기타 1이나 2를 고르고 녹음을 누르면 곡이 그 위치부터 함께 나오고, 멈추면 테이크가 레인에 놓입니다. 레인마다 볼륨과 음소거가 있고, 전체나 끌어서 고른 구간을 WAV로 내보냅니다. 레인에 다시 녹음하면 화면의 테이크만 바뀌고 이전 파일은 폴더에 남습니다. 느리게 녹음한 테이크는 그 빠르기에서만 들립니다. 앱을 닫으면 타임라인은 비워집니다(파일은 남음).

#### 노브, 장면, 레벨

- **VST 노브**: 플러그인 카드를 오른쪽 클릭하고 `카드에 표시할 노브…`에서 고릅니다. 프리셋과 함께 저장됩니다.
- **장면**: 아래쪽 바의 `1`~`4`입니다. 빈 번호를 누르면 지금 소리가 담기고, 담긴 번호를 누르면 그 소리로 바뀝니다. 노브를 만지면 `*`가 붙고, 오른쪽 클릭해 다시 담거나 비웁니다. VST는 카드에 꺼낸 노브와 켜짐만 바뀝니다. `저장`을 눌러야 프리셋에 남습니다.
- **자동 레벨**: 장면 옆의 계기 버튼을 누르고 평소처럼 연주하면 블록과 프리셋의 크기를 맞춥니다. 앰프 앞의 블록은 음색이 달라지므로 건드리지 않습니다. 메뉴에서 되돌릴 수 있습니다.
- **리미터와 대기**: `오디오 설정`에서 켜고 끕니다. 리미터는 -0.3 dBFS를 넘는 소리만 줄이고 지연이 없습니다.
- **곡 순서**: 프리셋 목록 맨 아래에서 엽니다. `이 순서로 연주`를 켜면 이전/다음 프리셋과 프로그램 체인지가 곡을 따라갑니다.
- **백업**: `정보`에서 만들고 복원합니다. 복원은 앱을 다시 열 때 적용되고, 그 전 상태는 `Backups` 폴더에 남습니다. NAM, IR 파일과 플러그인은 들어가지 않습니다.

#### 플러그인 패키지

Windows 설치 파일에는 GPL·AGPL로 배포되는 플러그인 13종이 원본 그대로 들어 있습니다: Surge XT Effects, PedalLab, PeakEater, FILT-R, GATE-12, TIME-12, Prism Spiral, QDelay, Sirial, REEV-R, Dragonfly Reverb, CloudReverb, Reverbatim. 처음 실행할 때 검사해 `+ 블록` → `VST3`에 넣습니다.

함께 배포할 수 없거나 확실하지 않은 것은 `+ 블록`의 `무료 플러그인 받기…`에서 받습니다. `설치`를 누르면 제작자의 GitHub 배포 페이지에서 받아 크기와 SHA-256을 확인하고 Pedalo 전용 폴더에만 풉니다. Box4, Echo Dock, Redbean, The K-Bean은 원래 장비의 펌웨어 파일을 직접 넣어야 소리가 납니다. 자동으로 받을 수 없는 제작사는 공식 페이지를 열어 줍니다. 목록과 주소는 `assets/plugins/packages.json`에 있습니다.

#### MIDI 풋스위치

1. 위쪽 `MIDI`를 누르고 풋스위치가 연결된 입력을 켭니다.
2. 원하는 기능의 `지정`을 누르고 풋스위치를 밟습니다.
3. 블록 지정은 프리셋에 저장되므로 `저장`을 누릅니다. 다음/이전 프리셋, 튜너, 음소거와 연습 기능의 지정은 모든 프리셋에 공통입니다.

- 프로그램 체인지는 따로 지정하지 않아도 프리셋을 고릅니다. PC 0이 1번 프리셋이고, 번호는 프리셋 목록에 표시됩니다. 목록은 기본 프리셋 14개가 먼저라 직접 저장한 프리셋은 15번(PC 14)부터입니다. 0.3.0에서는 11번(PC 10)부터였으므로, 직접 저장한 프리셋을 PC로 고르던 경우 번호를 4만큼 올려 주세요. 0.2.0에서 PC로 프리셋을 고르던 경우에는 14만큼 올리세요.
- 익스프레션 페달은 `노브 추가…`에서 노브를 고른 뒤 페달을 끝까지 움직여 지정합니다. 노브를 오른쪽 클릭해도 됩니다. 프리셋과 함께 저장됩니다.
- 두 번 밟아야 한 번 반응하면 `래치 스위치`를 켜세요.

### 빌드

#### Windows

필요한 것: Visual Studio 2022 이상(C++), CMake 3.24 이상, AVX2 지원 CPU.
JUCE 9.0.7과 NeuralAmpModelerCore 0.6.2는 `external/`에 있으면 그것을 쓰고, 없으면 자동으로 내려받습니다.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

결과물: `build\Pedalo_artefacts\Release\Pedalo.exe`

#### 설치 파일

[Inno Setup 6](https://jrsoftware.org/isinfo.php)이 있으면 `build\installer\Pedalo-<버전>-Setup.exe`를 만듭니다.

```powershell
cmake --build build --config Release --target installer
```

처음에는 함께 넣을 플러그인을 내려받아(SHA-256 확인) `build\plugins`에 모읍니다. 기본은 현재 사용자용 설치라 관리자 권한이 필요 없습니다. 제거해도 `%APPDATA%\Pedalo`의 프리셋과 설정은 남습니다. 버전은 `CMakeLists.txt`의 `project(... VERSION ...)`에서 바꿉니다. 아이콘은 `python assets\make_icon.py`로 다시 만듭니다. 장비 그림은 Blender와 Pillow가 있으면 `python assets\gear\make_gear.py "<blender.exe 경로>" [이름…]`으로 다시 만듭니다. 만들어진 그림이 저장소에 있으므로 빌드에는 필요 없습니다.

#### macOS

필요한 것: macOS 12 이상, Xcode, CMake 3.24 이상. Apple Silicon과 Intel(AVX2)에서 모두 실행되는 앱을 만듭니다.

```sh
cmake -S . -B build -G Xcode
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --build build --config Release --target installer
```

결과물은 `build/Pedalo_artefacts/Release/Pedalo.app`과 `build/installer/Pedalo-<버전>.dmg`입니다. 기본 서명은 임시(ad-hoc) 서명이라, 다른 맥에서는 실행이 막힐 수 있습니다. 배포하려면 `-DPEDALO_SIGN_IDENTITY="Developer ID Application: ..."`로 구성한 뒤 DMG를 `xcrun notarytool`로 공증하세요.

#### iOS (미리보기)

Xcode가 필요합니다. 시뮬레이터용은 `iphoneos`를 `iphonesimulator`로 바꿉니다. 서명 없이 빌드하므로 기기에 넣으려면 Xcode에서 서명하거나 `Payload/Pedalo.app`으로 묶은 IPA를 직접 서명해야 합니다.

```sh
cmake -S . -B build/ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DPEDALO_BUILD_TESTS=OFF -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO
cmake --build build/ios --config Release --target Pedalo -- -sdk iphoneos
```

#### Android (미리보기)

Android SDK(플랫폼 36, NDK 28.2.13676358), JDK 17, CMake 3.24 이상이 필요합니다. `android/`의 Gradle 프로젝트가 루트 `CMakeLists.txt`를 그대로 씁니다. SDK에 든 CMake는 오래됐으므로 `android/local.properties`의 `cmake.dir`로 새 CMake를 가리키고, `android/app/build.gradle`의 CMake `version`을 그 버전에 맞춥니다.

```sh
cd android
printf 'sdk.dir=%s\ncmake.dir=/opt/homebrew\n' "$HOME/Library/Android/sdk" > local.properties
./gradlew assembleRelease
```

결과물은 `android/app/build/outputs/apk/release/app-release.apk`이고 디버그 키로 서명됩니다.

### 테스트

```powershell
ctest --test-dir build -C Release --output-on-failure -j 4
```

설치된 실제 플러그인은 수동으로 점검합니다. 두 번째 명령의 `0`은 목록 번호이고, 크래시하거나 멈추면 호출 스택을 출력합니다.

```powershell
build\PedaloTests_artefacts\Release\PedaloTests.exe scan-installed build\list.xml
build\PedaloTests_artefacts\Release\PedaloTests.exe host build\list.xml 0 build\editor.png
```

NAM 출력은 NeuralAmpModelerCore와, IR은 시간 영역 직접 컨볼루션과 비교합니다. 플러그인 테스트는 함께 빌드되는 작은 VST3를 스캔, 호스팅하고 일부러 크래시와 멈춤을 일으킵니다.

### 구조

- `src/engine`: 오디오 스레드에서 도는 코드. 체인 교체는 원자적 포인터로 하며 락과 메모리 할당이 없음
- `src/session`: 블록 목록, 백그라운드 로딩, 프리셋(기본 프리셋은 `FactoryPresets.cpp`), 플러그인 스캐너
- `src/practice`: 리듬, 백킹트랙, 루퍼, 녹음, 트랙 분리
- `src/ui`: 화면
- `src/Language.h`: 한국어와 영어 문구를 `tr (u8"…", u8"…")`로 나란히 적음

### 개인정보

앱은 개인정보를 수집하거나 전송하지 않습니다. 자세한 내용은 [PRIVACY.md](PRIVACY.md#pedalo-개인정보-처리방침)에 있고, 앱의 `정보` 창에서도 볼 수 있습니다.

### 기여자

- [blueriderx](https://github.com/blueriderx)
- [Claude](https://claude.com/claude-code) (Anthropic의 AI): 코드, 테스트, 문서 작성

### 후원

| 카카오페이 | 토스 |
| --- | --- |
| <img src="assets/support-kakao.jpg" width="180" alt="카카오페이 후원 QR 코드"> | <img src="assets/support-toss.jpg" width="180" alt="토스 후원 QR 코드"> |

휴대폰에서는 [카카오페이 링크](https://qr.kakaopay.com/2810060111426499510029069c402730)를 누르세요.

### 라이선스

Copyright © 2026 blueriderx

Pedalo는 [GNU Affero General Public License v3.0](LICENSE)(AGPL-3.0-only)으로 배포합니다. 수정하거나 재배포할 때는 같은 라이선스로 소스를 공개해야 합니다.

- [JUCE](https://github.com/juce-framework/JUCE): AGPLv3 (또는 상용)
- [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore): MIT
- [Guitarix](https://github.com/brummer10/guitarix)의 캐비닛 IR 5개: GPL v2 이상(여기서는 v3)
- Steinberg ASIO SDK(Windows): GPLv3 (또는 Steinberg와의 계약)

- 함께 설치되는 플러그인 13종: 각각 GPL-3.0 또는 AGPL-3.0. 라이선스와 소스 주소는 설치 폴더의 `Plugins`에 있습니다.

그 밖의 라이브러리를 포함한 전체 고지는 빌드할 때 `build/THIRD-PARTY-NOTICES.txt`로 만들어집니다. VST와 ASIO는 Steinberg Media Technologies GmbH의 상표입니다.

---

## English

An effects host for guitarists (Windows, macOS). Combine NAM (Neural Amp Modeler) models, cabinet IRs and VST3 effects in one chain, in any order.

![The main window of Pedalo](docs/main-en.png)

| Recording | Rhythm |
| --- | --- |
| ![Recording](docs/recording-en.png) | ![Rhythm](docs/rhythm-en.png) |

### Download

Get it from **[GitHub Releases](https://github.com/blueriderx/Pedalo/releases/latest)**. The release notes explain how to install it.

| File | For |
| --- | --- |
| `Pedalo-<version>-Setup.exe` | Windows 10 1809 or later (64-bit) |
| `Pedalo-<version>.dmg` | macOS 12 or later (Apple silicon, Intel) |
| `Pedalo-<version>-unsigned.ipa` | iPhone and iPad, iOS 15 or later. **Preview**: not signed, so you have to sign it yourself to install it. |
| `Pedalo-<version>.apk` | Android 7.0 or later (arm64). **Preview**: signed with the debug key. |

0.3.4 is for Windows only. Get the macOS, iPhone, iPad and Android files from [0.3.3](https://github.com/blueriderx/Pedalo/releases/tag/v0.3.3).

From 0.3.3, the Windows app looks for a new version when it starts. Press `Update` in the bottom bar to download it, check its size and SHA-256, install it and open the app again. You can turn the check off under `About`.

The previews have only been checked in the simulator and the emulator, not on real devices yet. They can't use plug-ins (VST3, Audio Unit).

### Features

- **NAM**: `.nam` models (A1, A2, LSTM and so on), resampled automatically when the device runs at a different sample rate. A2 files that contain a smaller model can use less CPU with `NAM A2 LIGHT` in `Audio settings`
- **Cabinet IRs**: WAV, AIFF and FLAC, mono or stereo, up to 2 seconds, with a frequency response display and low/high cut
- **VST3 effects**: scanning loads each plug-in for real in a separate process, so one that crashes is left out without affecting the app
- **Built-in amps and cabinets**: [seven amps and nine cabinets](#built-in-amps-and-cabinets) that play at once, without any file
- **Gear that looks real**: 28 pedals, 7 amps, 9 cabinets, the noise gate, EQ, NAM and IR, modelled and rendered in 3D. Colour and shape tell which real pedal or amp a circuit comes from (without logos or trademarks), and the add menu and tooltips name it. Knobs turn, and the footswitch or toggle switches the block. Inside the A/B lanes they are shown as low cards
- **Zoom**: blocks from 50 to 200 %, or the whole chain in view at once
- **Built-in blocks**: a [noise gate](#noise-gate-learning) that sets itself to your noise, EQ, and [28 effects](#built-in-effects), many of them modelled on well-known pedals whose circuits are public
- **Two lanes, A and B**: split the chain in one place for dual amps, IR blending or mixing in the dry sound, with balance, level, pan and polarity per lane. Latency differences between the lanes are lined up automatically
- **Plug-in knobs on the card**: pick up to eight parameters and turn them without opening the plug-in's window
- **Four scenes**: change which blocks are on and where the knobs stand, all at once, within a preset. No gap in the sound; also by footswitch
- **Auto level and limiter**: measures while you play to bring presets to the same loudness, and keeps the output from clipping
- **Standby**: lets the blocks rest when you haven't played for a while, to save CPU, and is back with the first note
- **Setlists**: presets and scenes in the order of a show, stepped through with next/previous or MIDI
- **Backup and restore**: presets, setlists and settings in one zip (Windows, macOS)
- **[Plug-in packages](#plug-in-packages)**: thirteen freely distributable plug-ins come with the installer, seven more install with a click (Windows)
- **MIDI footswitches and pedals**: change presets and scenes, move knobs with an expression pedal, turn blocks on and off, tuner, mute, looper, backing track, rhythm, recording. Assign by pressing the switch (CC, Note, PC)
- **[Practice](#practice)**: metronome and drum machine, backing tracks (finds tempo and key, plays slower or in another key, loops a part), looper, recording. On Windows and macOS, songs can be split into tracks to mute the guitar
- **Tuner**, tempo, input and output meters, round-trip latency and CPU display
- **Korean and English**: Korean when Windows/macOS is displayed in Korean, English otherwise. Change it under `About`; it applies at once
- **Presets**: fourteen built-in ones, from clean to high gain and a dual amp. The old sound keeps playing until the new preset is completely ready
- Windows: ASIO, WASAPI, DirectSound / macOS: CoreAudio, Audio Unit effects

> The macOS version has only been checked on an Apple silicon Mac, not on an Intel Mac yet.

### How to use

The buttons at the top are, from the left: save, `+ Block` (adds a block), tuner, MIDI and audio settings. Point at one to see its name; a line under it means it is on. Input, tempo, output and mute are in the bar at the bottom.

1. The first start is **muted** to prevent feedback. Choose your device (ASIO recommended) and buffer size in `Audio settings`, which gives advice for your device at the bottom, then turn it off with the red speaker button in the lower bar.
2. Drop a `.nam` or IR file on the window, or press the file button on a card. ◀ ▶ step through the files in the same folder.
3. Run `+ Block` → `Scan for VST3` once, and your plug-ins appear in the `VST3` menu. Click a VST3, NAM or IR block to put another plug-in or file in its place.
4. Drag cards to reorder them. Right-click a card for its menu. Double-click a knob to reset it.

| Key | Action |
|---|---|
| `T` | Tuner (the output is off while it is on) |
| `M` | Mute |
| `PageUp` / `PageDown` | Previous / next preset |
| `Ctrl+S` | Save preset |
| `Ctrl+wheel`, `Ctrl` `+` / `-` | Larger / smaller blocks (or use the buttons at the bottom right) |
| `Ctrl+0` | Blocks at 100 % |

Settings and presets are stored in `%APPDATA%\Pedalo` (`~/Library/Application Support/Pedalo` on macOS). The environment variable `PEDALO_DATA_DIR` changes this. On a Mac, use `Cmd` instead of `Ctrl`.

#### Noise gate learning

Press `Learn` on the noise gate and keep the strings damped for 4 seconds: `Threshold` is set to the noise that was heard. The first second doesn't count, so there is time to move your hand. If a string rings meanwhile, or there is no input signal, nothing changes and the card says why. Learn again after changing the guitar, the pickup or the input gain. The result can be adjusted with the `Threshold` knob, and stays in the preset once you press `Save`.

#### Built-in amps and cabinets

The first start has a noise gate, an amp and a cabinet in the chain. Change the model with ◀ ▶ on the card, or by clicking its name. Drop a `.nam` or IR file on such a card and the file takes its place.

| Amp | Circuit |
|---|---|
| US Clean | Fender Twin Reverb (AB763), normal channel |
| Tweed Crunch | Fender Bassman 5F6-A, Marshall 1959 |
| British Lead | Marshall JCM800 2203, with the 6550s of the amps sold in the USA |
| US Deluxe | Fender Deluxe Reverb (AB763), without reverb and vibrato |
| British Plexi | Marshall 1959 Super Lead, lead channel, EL34 |
| British Chime | Vox AC30 with top boost. The original has no middle control; `Mid` at 5 is the original circuit |
| Modern Lead | Soldano SLO-100, overdrive channel, without the effects loop |

The valves are computed with Koren's equations and the tone stacks from their part values. Values that the sources don't give are usual ones; the phase inverter and the speaker's load are simplified. All but `British Lead` and `Modern Lead` have a `Master` that the originals don't. None has been compared with measurements of a real amp. They are mono.

There are two kinds of cabinets.

`2x12 Open US`, `2x12 Open UK`, `4x12 Closed Vintage` and `4x12 Closed Modern` are **not measured IRs**. Their low resonance follows the speakers' data sheets; the rest is drawn by us as filters, in the shape that a close dynamic microphone typically gives. `Mic Edge` darkens the sound like the edge of the cone. None of this has been compared with measurements of real amps or cabinets. The sources are listed in `src/engine/Amps.cpp`.

`1x12 IR`, `1x15 IR`, `2x10 IR`, `4x12 IR` and `US Modern IR` are impulse responses from the [Guitarix](https://github.com/brummer10/guitarix) project (GPL v2 or later, © 2012 Hermann Meyer, Andreas Degert, Pete Shorthose, Steve Poskitt). `US Modern IR` is called `mesa` there. Guitarix doesn't say which cabinets and microphones they were recorded with, or how. With `Mic Edge` where it starts (30 %) they sound as in the original data.

#### Built-in effects

Choose them under `+ Block`. Compressors, wah, drives, boosts, octaver, pitch, volume and the acoustic simulator go in front of the amp, the others to the end of the chain.

| Block | Circuit or source | How it is made |
|---|---|---|
| 808 Overdrive | Ibanez Tube Screamer TS808 | clipping and tone stages computed from the part values |
| Op-Amp Distortion | ProCo RAT | computed from the part values, including the slow LM308 |
| Sustain Fuzz | Electro-Harmonix Big Muff Pi | simplified transistor stages, tone stage from the part values |
| Round Fuzz | Dallas Arbiter Fuzz Face (silicon) | both transistors solved together |
| OTA Compressor | MXR Dyna Comp | follows the circuit in its principle and recovery time only |
| Inductor Wah | Dunlop Cry Baby | J. O. Smith's published model; `Auto` follows how hard you play |
| Four-Stage Phaser | MXR Phase 90 | four all-pass stages; `Feedback` off is the early version |
| BBD Chorus | Boss CE-2 | filters from the part values, the depth of the sweep is our choice |
| Analog Delay | Boss DM-2 family | repeats get darker; up to 1 second, `Note` follows the tempo |
| Plate Reverb | Dattorro, *Effect Design Part 1* (1997) | structure and constants of the paper |
| Tremolo | no particular product | volume modulation |
| Studio Compressor | Giannoulis et al., *Digital Dynamic Range Compressor Design* (2012) | structure of the paper; `Blend` mixes in the dry signal |
| High-Gain Drive | no particular product | three clipping stages and a three-band EQ; `Tight` cuts the lows in front |
| BBD Flanger | no particular product | a short delay moving between 0.5 and 10 ms; the range is our choice |
| Digital Delay | no particular product | clean repeats, up to 2 seconds; `Note` follows the tempo, `Ping-Pong` goes from side to side |
| Treble Booster | Dallas Rangemaster | one germanium transistor, computed from the part values; the transistor itself is fitted by us |
| Transparent Drive | Paul Cochrane Timmy | computed from the part values; `Bass` works before the clipping, `Treble` after it |
| Clean Blend Drive | Klon Centaur | two clean paths and the germanium clipping, computed from the part values |
| Blues Drive | Boss BD-2 | filters from the part values, its transistor gain stages simplified; the wiring of the tone knob is a guess |
| Transistor Distortion | Boss DS-1 (before 1994) | simplified transistor stage, the rest from the part values |
| Op-Amp Fuzz | Electro-Harmonix Big Muff (op-amp version) | computed from the part values |
| Clean Boost | no particular product | up to 24 dB without distortion, with bass and treble |
| Graphic EQ | no particular product | seven bands from 100 Hz to 6.4 kHz, ±12 dB each |
| Acoustic Simulator | no particular product | filters that take out a pickup's middle and add the resonance of a body |
| Vibrato | no particular product | moves the pitch by up to ±100 cents |
| Poly Octaver | method of Thuillier, *Real-Time Polyphonic Octave Doubling for the Guitar* (2016) | an octave below and above, of chords too |
| Pitch Pedal | no particular product | up to two octaves either way; assign `Position` to an expression pedal |
| Volume Pedal | no particular product | assign `Position` to an expression pedal |

None of them has been compared with measurements of a real pedal. The drives are mono and add a few samples of latency. Product names are trademarks of their owners, given only to say which circuit a block is based on; they have no connection with Pedalo. The sources are listed in `Pedals.cpp`, `Drives.cpp`, `Modulation.cpp` and `Pitch.cpp` in `src/engine`. Older versions leave these blocks out when they open a preset that has them.

#### Lanes A and B

1. `+ Block` → `Split into lanes A and B` moves everything from the last NAM to the cabinet IR into lane A, and adds an empty lane B and an `A/B Mix` card.
2. Press the `+` at the end of a lane, or drag a card or file to the row you want. A lane left empty mixes in the sound from before the split.
3. Set the balance (`A - B`), levels and pan on `A/B Mix`. If the low end disappears when mixing, try `Invert B`. Its power button leaves only A, and can be assigned to a footswitch.
4. To blend two IRs, put one in each lane. To use both with a single amp, move the amp in front of the split.
5. Press ✕ on `A/B Mix` to go back to one path.

Presets with lanes don't open in version 0.1.1 or older. Lanes are lined up by the latency that plug-ins report, so a plug-in that reports it wrongly can be off.

#### Practice

A small tuner and the rhythm sit to the left of the chain, and the song below it (the `Tools` button at the top hides or shows them; phones don't have them). The `Home` button at the top brings you back to the chain from any view, while playing and recording go on. The arrow button on each opens it large: the tuner and the backing track take the place of the chain in the main window, and the rhythm gets a window of its own to keep open. Tuner, rhythm, backing track, looper and recording each have a button at the top as well. The sound goes on when you close them, and the buttons are marked while anything is on. The small tuner leaves the output on.

- **Rhythm**: nine metronomes and thirteen drum patterns, with drums synthesised in code. Press the cells to change a pattern (your changes are saved); count-in, tap tempo, and a trainer that speeds up every few bars.
- **Backing track**: one to six wav, aiff, flac, ogg or mp3 files play as the tracks of one song, up to 15 minutes long. 25 to 150 % speed at the same pitch, ±12 semitones, a bar under the waveform to drag to another place, a loop set by dragging on the waveform or with A and B, level, mute and solo per track, and mix export. Opening a song finds its tempo (BPM) and key; what is shown follows the speed and key you set. `Use tempo` sets rhythm and delays to the song. These are estimates: a tempo can come out at half or double, which the same menu corrects. The analysis stays on your device.
- **Track separation** (Windows, macOS): splits a song into drums, bass, guitar, vocals, piano and the rest, and mutes the guitar. It uses the `htdemucs_6s` model of [Demucs](https://github.com/sevagh/demucs.cpp) (about 55 MB). The model isn't part of the app: the first time, the app explains it and fetches it once from Hugging Face when you press `Download`. Its authors say the licence of the weights is unclear, because part of the training data was for research use. It takes a few minutes, and longer than the song itself on slower computers.
- **Looper**: up to two minutes. Each press records, plays or overdubs; the last overdub can be undone. With the rhythm running, the first take is fitted to whole bars.
- **Recording**: each take goes into a folder with `Guitar.wav` (with the effects), `DI.wav` (the input before them), `Backing.wav` if anything played along, and `Mix.wav` once you stop, all 24 bit. They go to `Pedalo` in your music folder; on iPhone and iPad to `Pedalo › Recordings` in the Files app, on Android to `Pedalo` in Documents. The guitar is moved earlier by the round-trip latency, so that it lines up with the backing. The time line has two guitar lanes and the backing track. Choose guitar 1 or 2 and press record: the song plays along from where it is, and the take is put on the lane when you stop. Each lane has a level and a mute, and everything, or a part marked by dragging, can be exported as WAV. Recording to a lane again replaces the take on screen; the files of the old one stay in their folder. A take recorded at another speed is heard only at that speed. The time line is empty again after the app closes (the files stay).

#### Knobs, scenes, levels

- **Plug-in knobs**: right-click a plug-in's card and choose `Knobs on the card…`. Saved with the preset.
- **Scenes**: `1` to `4` in the bottom bar. An empty one stores the present sound, a stored one brings its sound back. A `*` means a knob was turned since; right-click to store again or clear. Of plug-ins, scenes change the knobs shown on the card and whether they are on. Press `Save` to keep them in the preset.
- **Auto level**: press the gauge next to the scenes and play as usual; blocks and preset are brought to the same level. Blocks in front of an amp are left alone, as that would change the tone. The menu can undo it.
- **Limiter and standby**: in `Audio settings`. The limiter only turns down what exceeds -0.3 dBFS and adds no latency.
- **Setlists**: at the end of the preset list. With `Play in this order` on, next/previous and program changes follow the songs.
- **Backup**: made and restored under `About`. Restoring happens when the app opens again, and what was there before is kept in the `Backups` folder. NAM and IR files and plug-ins are not included.

#### Plug-in packages

The Windows installer contains thirteen unmodified plug-ins released under the GPL or AGPL: Surge XT Effects, PedalLab, PeakEater, FILT-R, GATE-12, TIME-12, Prism Spiral, QDelay, Sirial, REEV-R, Dragonfly Reverb, CloudReverb and Reverbatim. They are checked at the first start and appear under `+ Block` → `VST3`.

What can't be shipped, or not for certain, is under `Get free plug-ins…` in `+ Block`. `Install` downloads from the maker's release page on GitHub, checks size and SHA-256, and unpacks into a folder only Pedalo uses. Box4, Echo Dock, Redbean and The K-Bean make no sound until you give them the firmware file of the original device. For makers that don't allow automatic downloads, the official page opens. The list with all addresses is `assets/plugins/packages.json`.

#### MIDI footswitches

1. Press `MIDI` at the top and turn on the input your footswitch is connected to.
2. Press `Assign` next to a function, then press the footswitch.
3. Assignments of blocks are saved with the preset, so press `Save`. Next/previous preset, tuner, mute and the practice functions are shared by all presets.

- Program changes choose presets without any assignment. PC 0 is preset 1; the preset list shows the numbers. The fourteen built-in presets come first, so your own start at 15 (PC 14). In 0.3.0 they started at 11 (PC 10): if you chose your own presets by PC there, add 4 to the numbers. If you chose presets by PC in 0.2.0, add 14 to the numbers.
- For an expression pedal, choose a knob under `Add a knob…`, then move the pedal all the way. Right-clicking a knob works too. Saved with the preset.
- If you have to press twice for each reaction, turn on `Latching switch`.

### Build

JUCE 9.0.7 and NeuralAmpModelerCore 0.6.2 are taken from `external/` if they are there, and downloaded otherwise.

#### Windows

You need Visual Studio 2022 or later (C++), CMake 3.24 or later and a CPU with AVX2.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

The result is `build\Pedalo_artefacts\Release\Pedalo.exe`. With [Inno Setup 6](https://jrsoftware.org/isinfo.php) installed, this makes `build\installer\Pedalo-<version>-Setup.exe` with the command below. The gear pictures are in the repository; with Blender and Pillow, `python assets\gear\make_gear.py "<path to blender.exe>" [names…]` renders them again.

```powershell
cmake --build build --config Release --target installer
```

#### macOS

You need macOS 12 or later, Xcode and CMake 3.24 or later. The app runs on both Apple Silicon and Intel (AVX2).

```sh
cmake -S . -B build -G Xcode
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
cmake --build build --config Release --target installer
```

The results are `build/Pedalo_artefacts/Release/Pedalo.app` and `build/installer/Pedalo-<version>.dmg`. The default signature is ad hoc, so other Macs may refuse to run the app. To distribute it, configure with `-DPEDALO_SIGN_IDENTITY="Developer ID Application: ..."` and notarise the DMG with `xcrun notarytool`.

#### iOS (preview)

You need Xcode. For the simulator, replace `iphoneos` with `iphonesimulator`. The build is not signed: to put it on a device, sign it in Xcode, or sign an IPA made of `Payload/Pedalo.app` yourself.

```sh
cmake -S . -B build/ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DPEDALO_BUILD_TESTS=OFF -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO
cmake --build build/ios --config Release --target Pedalo -- -sdk iphoneos
```

#### Android (preview)

You need the Android SDK (platform 36, NDK 28.2.13676358), JDK 17 and CMake 3.24 or later. The Gradle project in `android/` uses the root `CMakeLists.txt` as it is. The CMake in the SDK is too old, so point `cmake.dir` in `android/local.properties` at a newer one and set the CMake `version` in `android/app/build.gradle` to match it.

```sh
cd android
printf 'sdk.dir=%s\ncmake.dir=/opt/homebrew\n' "$HOME/Library/Android/sdk" > local.properties
./gradlew assembleRelease
```

The result is `android/app/build/outputs/apk/release/app-release.apk`, signed with the debug key.

### Tests

```powershell
ctest --test-dir build -C Release --output-on-failure -j 4
```

Installed plug-ins are checked by hand. `0` in the second command is the number in the list; a crash or hang prints the call stack (Windows).

```powershell
build\PedaloTests_artefacts\Release\PedaloTests.exe scan-installed build\list.xml
build\PedaloTests_artefacts\Release\PedaloTests.exe host build\list.xml 0 build\editor.png
```

NAM output is compared with NeuralAmpModelerCore, and IRs with direct time-domain convolution. The plug-in tests scan and host a small VST3 that is built along with them, and make it crash and hang on purpose.

### Structure

- `src/engine`: the code that runs on the audio thread. Chains are swapped through an atomic pointer, without locks or memory allocation
- `src/session`: the list of blocks, background loading, presets (the built-in ones are in `FactoryPresets.cpp`), the plug-in scanner
- `src/practice`: rhythm, backing tracks, looper, recording, track separation
- `src/ui`: the screen
- `src/Language.h`: Korean and English texts sit side by side as `tr (u8"…", u8"…")`

### Privacy

The app collects and sends no personal information. See [PRIVACY.md](PRIVACY.md#pedalo-privacy-policy), or `About` in the app.

### Contributors

- [blueriderx](https://github.com/blueriderx)
- [Claude](https://claude.com/claude-code) (AI by Anthropic): code, tests and documentation

### Support

[Buy me a coffee](https://buymeacoffee.com/blueriderxm)

### License

Copyright © 2026 blueriderx

Pedalo is distributed under the [GNU Affero General Public License v3.0](LICENSE) (AGPL-3.0-only). If you modify or redistribute it, you must publish the source under the same license.

- [JUCE](https://github.com/juce-framework/JUCE): AGPLv3 (or commercial)
- [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore): MIT
- Five cabinet IRs from [Guitarix](https://github.com/brummer10/guitarix): GPL v2 or later (used here under v3)
- Steinberg ASIO SDK (Windows): GPLv3 (or an agreement with Steinberg)

- The thirteen plug-ins that are installed along with it: GPL-3.0 or AGPL-3.0 each. Licences and source addresses are in `Plugins` in the program folder.

Building creates `build/THIRD-PARTY-NOTICES.txt` with the notices of these and all other libraries. VST and ASIO are trademarks of Steinberg Media Technologies GmbH.
