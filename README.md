# RC Car — 무선 조종과 AI 자율주행

TC275와 STM32를 기반으로 제작한 RC카이다. **PC에서 무선으로 직접 조종하거나, AI가 센서 정보를 바탕으로 장애물을 피하며 주행**할 수 있다.

## 주요 기능

### 1. 무선 조종

HC-12 무선 통신으로 PC에서 차량에 주행 명령을 보낸다. 사용자가 전진·좌회전·우회전·정지를 직접 선택한다.

| 키 | 동작 |
| --- | --- |
| `W` | 전진 |
| `J` | 좌회전 |
| `E` | 우회전 |
| `S` | 정지 |

### 2. AI 자율주행

전방 초음파 센서와 좌우 IR 센서로 주변 장애물을 감지한다. TC275에서 학습된 AI 모델이 주행 방향을 선택하고, 회피 규칙이 이를 보완한다.

- 장애물에 따라 전진·좌회전·우회전·정지를 선택한다.
- PC에서 `A`로 시작하고, `S`로 정지할 수 있다.
- 통신이나 센서에 문제가 생기거나 회피가 제한되는 상황에서는 정지한다.

기본 장애물 회피와 수동 정지는 실차에서 확인했다. 후진은 지원하지 않는다.

## 시연 영상

### 기능 시연

![실차 장애물 회피 시연](assets/media/driving-demo.gif)

### AI 가상환경 학습

![가상환경에서의 AI 주행 학습](assets/media/ai-training.gif)

## 하드웨어 구성

| 구성 요소 | 역할 |
| --- | --- |
| TC275 LITE KIT | AI 추론, 주행 판단, 모터 제어 |
| NUCLEO-F103RB | 초음파·IR 센서 측정, CAN으로 TC275에 전달 |
| HC-12 | PC와 차량 간 무선 통신 |
| L298N 2개 · TT 모터 4개 | 네 바퀴 구동 |

## 핀맵

MCU 핀 이름과 보드 커넥터 번호를 함께 표기한다. `X304-8`은 X304 커넥터의 8번 핀을 뜻한다.

### TC275 — 모터 제어

L298N 드라이버 D1은 앞바퀴, D2는 뒷바퀴를 담당한다. ENA·ENB는 PWM 속도 제어, IN1~IN4는 회전 방향 제어에 사용한다.

| 바퀴 | 드라이버 | PWM 핀 → 드라이버 입력 | 방향 핀 → 드라이버 입력 |
| --- | --- | --- | --- |
| 왼쪽 앞 (FL) | D1 | P02.4 / X304-8 (D7) → ENA | P33.0 / X2-28 → IN1, P33.1 / X2-29 → IN2 |
| 오른쪽 앞 (FR) | D1 | P02.5 / X304-7 (D6) → ENB | P33.2 / X2-30 → IN3, P33.3 / X2-31 → IN4 |
| 왼쪽 뒤 (RL) | D2 | P02.6 / X303-1 (D8) → ENA | P33.4 / X2-32 → IN1, P33.5 / X2-33 → IN2 |
| 오른쪽 뒤 (RR) | D2 | P02.7 / X303-2 (D9) → ENB | P33.6 / X2-34 → IN3, P33.7 / X2-35 → IN4 |

ENA·ENB 점퍼캡은 제거하고 각 입력에 10kΩ 풀다운을 연결한다. 두 드라이버의 5V Enable 점퍼캡은 유지하며 +5V 단자는 연결하지 않는다. 모터 전원은 배터리에서 드라이버로 직접 공급한다.

### STM32 — 센서 입력과 CAN

| 기능 | MCU 핀 | 보드 커넥터 | 연결 대상 |
| --- | --- | --- | --- |
| 초음파 송신 | PB5 | CN10-29 | HC-SR04 Trig |
| 초음파 수신 | PB6 | CN10-17 | HC-SR04 Echo → 2.2kΩ/3.3kΩ 분압 → PB6 |
| 왼쪽 IR 입력 | PA0 | CN7-28 | 왼쪽 IR Vo → 10kΩ/10kΩ 분압 → PA0 |
| 오른쪽 IR 입력 | PA1 | CN7-30 | 오른쪽 IR Vo → 10kΩ/10kΩ 분압 → PA1 |
| CAN 송신 | PA12 | CN10-12 | SN65HVD230 모듈 CAN_TX (P1-1) |
| CAN 수신 | PA11 | CN10-14 | SN65HVD230 모듈 CAN_RX (P1-2) |

분압 저항은 **신호 쪽 저항 / GND 쪽 저항** 순서로 표기한다. MCU 입력은 두 저항 사이에 연결한다. 초음파·IR 센서 전원은 STM32의 5V(CN7-18)를 사용하고, CAN 모듈은 3.3V(CN7-16)와 GND(CN7-22)를 사용한다.

### 보드 간 CAN 연결

| STM32 측 SN65HVD230 모듈 | TC275 LITE KIT |
| --- | --- |
| CANH / can1-2 | CAN 헤더 1번 CANH |
| CANL / can1-1 | CAN 헤더 2번 CANL |

TC275는 온보드 CAN 트랜시버를 사용한다. P20.8(TX), P20.7(RX), P20.6(STB)는 보드 내부 연결용이며 외부 CAN 배선은 CANH·CANL 헤더를 사용한다.

### TC275 — HC-12 무선 통신

| TC275 핀·커넥터 | 차량 HC-12 연결 |
| --- | --- |
| P15.0 / mikroBUS 13번 TX | RXD에 연결 |
| P15.1 / mikroBUS 14번 RX | TXD → 47kΩ/68kΩ 분압 → RX에 연결 |
| mikroBUS 10번 +5V | VCC |
| mikroBUS 9번 GND | GND |
| 연결 없음 | SET은 개방 |

PC 측은 PL2303TA의 TXD → HC-12 RXD, RXD ← HC-12 TXD로 교차 연결하며, 5V와 GND를 각 모듈의 VCC와 GND에 연결한다.

TC275 GND(X2-1), STM32 GND(CN7-20), 두 모터 드라이버의 GND는 공통으로 연결한다. MCU 입력으로 들어오는 Echo·IR·차량 HC-12 TXD 신호에는 위 분압 회로를 사용한다.

## 실행 방법

두 보드에 펌웨어를 다운로드하고 **TC275와 STM32를 모두 RUN 상태**로 둔다. 프로젝트 루트에서 PowerShell을 열어 사용할 모드 하나를 실행한 뒤, HC-12 COM 포트를 입력한다.

### 무선 조종 시험

아래 모드는 `W`·`J`·`E`를 누르면 해당 방향으로 구동하고 **1초 후 정지 명령**을 보낸다. `Ready`가 나온 뒤 조작한다.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\tc275-hc12-console.ps1 -WirelessOnly -MeasureMotion -DurationMs 1000
```

### AI 자율주행

`Ready`가 나오면 `A`를 눌러 연속 회피 주행을 시작한다.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\tc275-hc12-console.ps1 -WirelessOnly -AutoContinuous
```

두 모드 모두 **`S`는 정지 요청, `Q`는 정지 후 종료**이다. 정지 후 다시 출발하려면 차량이 멈춘 것을 확인하고 **H → Ready → 시작 키** 순서로 조작한다.

## 빌드 환경

| 대상 | IDE | 가져올 폴더 | 프로젝트 이름 |
| --- | --- | --- | --- |
| TC275 | AURIX Development Studio | `tc275/` | `TC275_test` |
| STM32 | STM32CubeIDE | `stm32/` | `RC_Car_F103RB` |

각 IDE에서 해당 폴더를 기존 프로젝트로 가져온 뒤 빌드·다운로드한다. 프로젝트 루트 대신 보드별 폴더를 선택한다. 다른 경로에 복제했다면 TC275 디버그 설정의 ELF 경로도 확인한다.

## 폴더 구성

```text
RC_Car/
├── assets/media/ 시연 GIF·프로젝트 사진
├── tc275/       TC275 펌웨어
├── stm32/       STM32 펌웨어
├── tools/       PC 조종·보정 도구
├── simulation/  Webots 시뮬레이션·AI 학습
├── tests/       코드 검증
└── output/      학습 모델·평가 기록·보정 데이터
```

## 상세 문서

- [시뮬레이션과 학습](simulation/webots/README.md)
