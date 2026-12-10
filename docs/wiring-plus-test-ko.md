# HZI+ 올인원 배선 테스트

상태: 초안, rev 1, 2026-12-10. [wiring-plus-v1.md](wiring-plus-v1.md) (rev 4)의 모든 배선을
**한 번에, 콘솔 하나로** 점검하는 테스트 프로그램입니다. 보드에서는 아직 한 번도 돌려 보지 않았습니다
(PC 시뮬레이터와 빌드까지만 확인, 맨 아래 "개발자 메모").

기존 테스트(`cpu_wiring`, `haltz_gpu_wiring`, `esp32dev_wiring`)는 **원본 HZI용**입니다. 특히 S3의 것은
GPIO4~7을 RC522 신호로 흔들기 때문에 HZI+에서는 쓰지 않습니다. HZI+는 이 문서의 테스트를 씁니다.

## 구조

```
   S3 (지휘자: cpu_plustest)  ── 콘솔 하나에 보고서 ──▶ PC
     │  GPU 링크 (SPI, 선 7개)         │  I/O 링크 (UART, 선 3개)
     ▼                                 ▼
   Pico #1 (에이전트)               ESP32 (에이전트)
   haltz_gpu_plustest.uf2           esp32dev_plustest
```

- S3가 링크로 Pico·ESP32에 명령을 보냅니다: "LED를 이 순서로 켜", "노브 값을 읽어", "부저를 울려",
  "이 선을 깜박여", "TFT/HDMI에 이 그림을 그려".
- 프로그램이 **스스로 읽을 수 있는 것**(링크, 리셋선, 노브, 버튼, 스틱)은 자동으로 PASS/FAIL과 확인할 선을 알려 줍니다.
- **눈과 귀로만 판단되는 것**(LED, 색, 소리)은 보여 주고 묻습니다. 대답은 **버튼 또는 키**:

| 대답 | 보드 버튼 | 콘솔 키 |
|---|---|---|
| 예 (잘 됨) | **STEP** | `y` |
| 아니오 (이상함) | **BOOT** (S3) | `n` |
| 건너뛰기 (아직 안 달았음) | **전원 버튼** | `s` |
| 다시 보기 (링크 바 순서) | | `r` |

  30초 동안 대답이 없으면 "확인 안 됨"으로 기록하고 넘어갑니다. STEP이 아직 없으면 키 `y`를 쓰세요.
- 링크가 죽은 보드의 항목은 **자동으로 건너뜁니다**. 나머지는 계속 돕니다.
- 끝에 **보고서**가 나옵니다. 걸리는 시간은 대답을 바로 하면 약 4~5분입니다.

## 올리는 순서 (저장소 루트에서)

**Pico와 ESP32를 먼저, S3를 마지막에.** S3가 시작하자마자 다른 두 보드를 리셋하고 말을 걸기 때문입니다.

| 순서 | 보드 | 명령 |
|---|---|---|
| 1 | Pico #1 | `cmake -S firmware/gpu-pico -B firmware/gpu-pico/build -G Ninja` 후 `cmake --build firmware/gpu-pico/build --target haltz_gpu_plustest`. 결과 `firmware/gpu-pico/build/haltz_gpu_plustest.uf2`를 BOOTSEL 드라이브(`RPI-RP2`)에 복사 |
| 2 | ESP32 | `~/.platformio-haltz-io/penv/bin/pio run -d firmware/io-esp32 -e esp32dev_plustest -t upload` |
| 3 | S3 | `~/.platformio/penv/bin/pio run -d firmware/cpu-s3 -e cpu_plustest -t upload -t monitor` |

- S3 콘솔은 115200입니다. UART 포트와 네이티브 USB 어느 쪽에 연결해도 보고서가 나오고, 키 입력(`y` `n` `s` `r`)도 두 포트 모두에서 받습니다 (`con_keys.c`).
- DevKitC-1이 **v1.1**이면 (RGB LED가 GPIO38) `firmware/cpu-s3/platformio.ini`의 `[env:cpu_plustest]`
  `build_flags`에 `-DPIN_RGB_LED=38`을 더합니다. RGB 항목이 FAIL이면 이 경우일 수 있습니다.
- Pico의 HDMI 시험은 기본 빌드(wiring 2, 252 MHz)에만 들어갑니다. `-DHALTZ_GPU_WIRING=1` 또는 150 MHz로 빌드하면
  HDMI 항목은 "건너뜀"이 됩니다.
- 세 보드 모두 **같은 USB 허브(스위치)** 로 켜고 GND 공통 (wiring-plus-v1.md 규칙). 보드를 하나씩만 올려 둔 상태에서도 시작은 됩니다.

### 보드 하나만 켜도 되는 것 (S3 없이)
- **Pico**: 16개 LED가 하나씩 걷고, TFT가 빨강→초록→파랑→흰색→검정→색 막대를 반복하고, HDMI 모니터에도 같은 순서로 그림이 나옵니다.
  S3가 말을 걸기 시작하면 멈춥니다. 595 칩이나 TFT 배선을 S3 없이 먼저 볼 때 쓰세요.
- **ESP32**: 16개 LED가 하나씩 걷습니다.
- 두 보드의 자체 콘솔(Pico: USB 또는 GP0/GP1, ESP32: USB)은 링크 통계만 가끔 찍습니다. 보고서는 S3 콘솔에만 나옵니다.

## 검사 항목

| 단계 | 방식 | 무엇을 보나 | 통과 기준 |
|---|---|---|---|
| **GPU 링크** | 자동 | RESET (Pico를 1.5초 잡음: **RESET LED가 켜짐**), CS→FRAME, SCK→BUSY를 보통 핀으로, SPI 에코 **1, 4, 10 MHz** | 에코 20/20 블록. **10 MHz는 링크 바의 LED가 신호를 해치지 않는지** 보는 시험입니다 (wiring-plus-v1.md 규칙 5). 1 MHz만 통과하면 에이전트와 대화는 됩니다 |
| **I/O 링크** | 자동 | EN (ESP32를 1.5초 잡음: **EN LED가 켜짐**), 부팅 배너, 프레임 에코 8회 (00, FF, 55, AA, 난수 64바이트) | 8/8, 배너 수신 |
| **안 건드린 상태의 읽기값** | 자동 | CPU·버스·GPU 노브, 스틱 X/Y, I/O 노브 2개, 스틱 버튼, STEP, 전원 버튼 | 떠 있지 않음(잡음 작음), 0이나 최대로 붙어 있지 않음 |
| **CPU 모듈** | 눈 | 24칸 LED 스트립이 한 칸씩 걷고 → 전부 → 꺼짐, GPIO7 "GPU 기다림" LED 깜박임, 보드의 RGB LED(빨강·초록·파랑·흰색), 모듈 3V3 전원 LED 3개 | 예 |
| **GPU 모듈** | 눈 | 16칸 스트립, TFT (빨강·초록·파랑·흰색·검정·색 막대, 백라이트 어두워졌다 복귀), HDMI (색 막대, 빨강, 초록, 파랑, 흰색, 1픽셀 격자) | 예 |
| **I/O 모듈** | 눈·귀 | 16칸 스트립, 부저 A → B → 둘이 함께 (선 위 LED가 같이 반짝) | 예 |
| **링크 바 LED** | 눈 | GPU 바: MISO, BUSY, FRAME, SCK, MOSI, CS가 **차례로 3번씩 깜박**. I/O 바: ESP32 TX, S3 TX. (RESET과 EN의 LED는 위 링크 시험 중에 켜짐) | 모두 순서대로 깜박임. `r`로 다시 볼 수 있습니다 |
| **라이브 패널** | 손 | 아래 | 아래 |
| **스틱 방향** | 손 | 아래 | 아래 |

### 라이브 패널 (최대 90초)
화면의 안내대로 **한꺼번에** 합니다. 끝낸 것은 `>>`로 알려 줍니다.
- 노브 5개 (CPU, 버스, GPU, I/O 프로그램용, I/O 속도): 각각 **끝에서 끝까지** 돌립니다. 양쪽 끝(0~300, 3800~4095)을 모두 봐야 통과합니다.
  한쪽 끝만 보이면 그 끝의 3V3/GND 선이 빠진 것입니다 (보고서가 알려 줍니다).
- 버튼 3개: **STEP**, **전원 버튼**, **스틱을 누르기** (스틱 버튼).
- 이때 LED 스트립도 같이 움직입니다: CPU 스트립은 처음 두 칩이 CPU·버스 노브 막대, 세 번째 칩이 "끝낸 항목 수", GPU 스트립은 GPU 노브 막대, I/O 스트립은 첫 칩이 I/O 노브 막대와 스틱 버튼, 둘째 칩이 I/O 속도 노브 막대.
- 끝내려면 BOOT (또는 `n`)를 눌러도 됩니다. 못 본 것은 FAIL로 기록됩니다.

### 스틱 방향
"오른쪽으로 끝까지 미세요", 왼쪽, 위, 아래 순서로 묻습니다 (각 10초). 보고서가 다음을 구분합니다.
- 반대쪽으로 읽힘 → `firmware/io-esp32/main/board_pins.h`의 `STICK_INVERT_X` / `STICK_INVERT_Y`를 뒤집습니다.
- 다른 축이 움직임 → `STICK_SWAP_XY`를 켜거나 X/Y 선을 바로잡습니다.
- 안 움직임 → GPIO34 / GPIO35 선.

## 보고서

```
 CPU module     12 ok,  0 FAIL,  0 skipped,  0 unchecked
 GPU link        8 ok,  ...
 ...
 Look at these (the wire to check is printed under each):
  FAIL  [GPU link] SPI echo at 10 MHz: 13/20 blocks right
          -> only some bits wrong at this speed: the LED bar ...
```
- **FAIL**: 선이나 부품 문제. 줄 밑의 `->`가 볼 선을 말합니다. 고친 뒤 **BOOT**(또는 `r`)로 전부 다시 돌립니다.
- **skipped / no answer**: 검사하지 않은 것. FAIL이 없어도 이 줄들은 아직 안 본 것입니다.
- 마지막 줄이 `ALL PASS`이면 HZI+가 wiring-plus-v1.md대로 배선된 것입니다.

## 자주 나오는 FAIL과 원인

| 보고서 줄 | 볼 곳 |
|---|---|
| `Pico answers on CS/SCK` | Pico 전원·GND, `haltz_gpu_plustest.uf2`가 올라갔나, CS(S3 GPIO10→Pico GP5)·FRAME(GP21→GPIO14), SCK(GPIO12→GP6)·BUSY(GP20→GPIO9) |
| `RESET holds the Pico` | S3 GPIO21 → Pico RUN(30번 핀). 리셋선 LED는 **회로 B**여야 합니다 |
| `SPI echo at 1 MHz` 실패 | MOSI(GPIO11→GP4), MISO(GP7→GPIO13). 보고서의 설명(항상 0, 항상 1, 자기 데이터가 돌아옴, 일부 비트만)이 어느 쪽인지 알려 줍니다 |
| `SPI echo at 10 MHz`만 실패 | 링크 바 LED 저항을 **2.2 kΩ**으로, 선을 짧게, GND를 신호선 옆에 |
| `ESP32 boot banner` 없음 | ESP32 TX2(GPIO17)→S3 GPIO18, `esp32dev_plustest`가 올라갔나, EN(S3 GPIO8→EN) |
| `echo S3 -> ESP32 -> S3` | S3 GPIO17 → ESP32 RX2(GPIO16). "자기 바이트가 돌아옴"이면 TX와 RX가 붙은 것 |
| `EN holds the ESP32 in reset` | EN 선. EN LED는 **회로 B** |
| `... knob ... never moved` | 와이퍼 선이 떠 있음 (ADC 핀) |
| `... never reached the top / bottom` | 노브 한쪽 끝(3V3 또는 GND)의 선, 또는 끝까지 안 돌림 |
| `... reads pressed at rest` | 그 버튼 선이 GND에 닿아 있음 |
| 595 스트립 "none" | 595의 3V3·GND, OE→GND, MR→3V3, SER |
| 595 스트립이 "전부 깜박" | SRCLK 또는 RCLK 선이 끊김 |
| 595가 8칸만 켜짐 | 두 번째 칩의 SER(첫 칩의 QH')나 클록 |
| TFT 어두움 / 흰 화면 | 백라이트(BL, GP22) / SCK·MOSI·CS(GP10, GP11, GP9). 색·방향만 이상하면 배선이 아니라 `firmware/gpu-pico/src/tft.h`의 `TFT_INVERT`·`TFT_BGR`·`TFT_MADCTL` |
| HDMI 검은 화면 | 18번 핀 +5 V, 클록 쌍(GP14/GP15), GND. 색이 틀리면 데이터 쌍이 바뀜 (`board_pins.h`의 `PIN_HDMI_*`) |
| 링크 바 LED 어느 하나가 안 깜박임 | LED 방향, 1 kΩ 저항, 회로 A(켜짐 = HIGH)/B(켜짐 = LOW)를 바꿔 단 것 |

## 이 테스트가 보지 못하는 것
- **블루투스 키보드**와 페어링 (이 빌드에서는 블루투스가 꺼져 있음). [hziplus-v1.md](hziplus-v1.md) 8절 체크리스트 2번 이후를 보세요.
- LED가 **켜지는지**는 사람이 보고 판단합니다. 595에는 읽어 올 선이 없습니다.
- 링크가 오래 안정적인지, 버스 노브로 속도를 줄였을 때의 동작, 실제 프로그램 실행. 위 체크리스트(원본 빌드 → 플러스 빌드)의 몫입니다.
- HDMI는 신호의 질까지는 못 봅니다. 격자("fine checks")에서 반짝임이 없는지 눈으로 확인하세요.
- 테스트 통과 뒤에는 원본 빌드(`cpu`, `esp32dev`, GPU `haltz_gpu.uf2`)와 플러스 빌드로 다시 올려야 합니다.

## 개발자 메모

| 파일 | 역할 |
|---|---|
| `shared/haltz_proto/include/haltz/plustest.h`, `src/plustest.c` | 세 보드가 쓰는 대화: SPI 8바이트 블록(답은 한 블록 늦게 나옴), UART 프레임(`A5 cmd len payload cs` / 답은 `5A`), 걷는 LED, 노브 범위 추적, 잡음 판정 |
| `firmware/cpu-s3/src/plus_test.c` | 지휘자 (env `cpu_plustest`, `-DHALTZ_PLUS_TEST`). 자체 태스크(스택 10 KB)에서 돕니다 |
| `firmware/gpu-pico/src/plus_test.c` | Pico 에이전트 (CMake 타깃 `haltz_gpu_plustest`). 실제 `tft.c`와 `hdmi.c`를 씁니다 |
| `firmware/io-esp32/main/haltz_plus_test.c` | ESP32 에이전트 (env `esp32dev_plustest`) |

- PC 시험: `cmake -S shared/haltz_proto -B build-host -DHALTZ_BUILD_TESTS=ON` 후 빌드하면 `haltz_proto_tests`에 "HZI+ all-in-one wiring test" 항목이 있습니다.
- 3개 펌웨어가 모두 빌드되는 것과, 지휘자(`plus_test.c`)를 **가짜 ESP-IDF 드라이버 + 가짜 Pico/ESP32 에이전트 + 가상 시계의 "사용자"**
  위에서 PC로 돌려 정상 경로와 고장 시나리오(Pico 꺼짐, FRAME 끊김, 10 MHz 비트 오류, 에코 없음, 노브 고정, 스틱 축 뒤바뀜, 응답 n/s/없음)의
  보고서를 확인했습니다. 그 시뮬레이터는 저장소에 넣지 않았습니다.
- 시뮬레이터의 가짜 에이전트는 실제 에이전트의 답 형식을 **다시 구현한 것**이라, 형식이 어긋나는 오류는 실제 보드에서만 드러날 수 있습니다.
  보드에서 처음 돌릴 때는 `INFO` 줄("Pico test agent answers", "ESP32 test agent answers")이 먼저 PASS인지 보세요.
- 항목을 늘릴 때: 새 명령은 `plustest.h`에 번호를 더하고 두 에이전트의 `handle`에 case를 추가합니다 (모르는 명령에 에이전트는 답하지 않고, S3는 시간 초과로 보고합니다).
