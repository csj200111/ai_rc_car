# RC Car — 무선 조종과 AI 자율주행

TC275와 STM32를 기반으로 제작한 RC카입니다. **PC에서 무선으로 직접 조종하거나, AI가 센서 정보를 바탕으로 장애물을 피하며 주행**할 수 있습니다.

## 최종 모습

<img src="assets/media/rc-car-final.jpg" alt="TC275와 STM32를 탑재한 RC카의 최종 모습" width="480">

## 시연 영상

- [기능 시연 영상 보기](assets/media/driving-demo.mp4)
- [AI 가상환경 학습 영상 보기](assets/media/ai-training.mp4)

영상 링크를 눌러 파일을 열 수 있습니다. 미리보기가 지원되지 않으면 다운로드 후 재생하세요.

## 주요 기능

### 1. 무선 조종

HC-12 무선 통신으로 PC에서 차량에 주행 명령을 보냅니다. 사용자가 전진·좌회전·우회전·정지를 직접 선택합니다.

| 키 | 동작 |
| --- | --- |
| `W` | 전진 |
| `J` | 좌회전 |
| `E` | 우회전 |
| `S` | 정지 |

### 2. AI 자율주행

전방 초음파 센서와 좌우 IR 센서로 주변 장애물을 감지합니다. TC275에서 학습된 AI 모델이 주행 방향을 선택하고, 회피 규칙이 이를 보완합니다.

- 장애물에 따라 전진·좌회전·우회전·정지를 선택합니다.
- PC에서 `A`로 시작하고, `S`로 정지할 수 있습니다.
- 통신이나 센서에 문제가 생기거나 회피가 제한되는 상황에서는 정지합니다.

기본 장애물 회피와 수동 정지는 실차에서 확인했습니다. 후진은 지원하지 않습니다.

## 하드웨어 구성

| 구성 요소 | 역할 |
| --- | --- |
| TC275 LITE KIT | AI 추론, 주행 판단, 모터 제어 |
| NUCLEO-F103RB | 초음파·IR 센서 측정, CAN으로 TC275에 전달 |
| HC-12 | PC와 차량 간 무선 통신 |
| L298N 2개 · TT 모터 4개 | 네 바퀴 구동 |

## 실행 방법

두 보드에 펌웨어를 다운로드하고 **TC275와 STM32를 모두 RUN 상태**로 둡니다. 프로젝트 루트에서 PowerShell을 열어 사용할 모드 하나를 실행한 뒤, HC-12 COM 포트를 입력합니다.

### 무선 조종 시험

아래 모드는 `W`·`J`·`E`를 누르면 해당 방향으로 구동하고 **1초 후 정지 명령**을 보냅니다. `Ready`가 나온 뒤 조작합니다.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\tc275-hc12-console.ps1 -WirelessOnly -MeasureMotion -DurationMs 1000
```

### AI 자율주행

`Ready`가 나오면 `A`를 눌러 연속 회피 주행을 시작합니다.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\tc275-hc12-console.ps1 -WirelessOnly -AutoContinuous
```

두 모드 모두 **`S`는 정지 요청, `Q`는 정지 후 종료**입니다. 정지 후 다시 출발하려면 차량이 멈춘 것을 확인하고 **H → Ready → 시작 키** 순서로 조작합니다.

## 빌드 환경

| 대상 | IDE | 가져올 폴더 | 프로젝트 이름 |
| --- | --- | --- | --- |
| TC275 | AURIX Development Studio | `tc275/` | `TC275_test` |
| STM32 | STM32CubeIDE | `stm32/` | `RC_Car_F103RB` |

각 IDE에서 해당 폴더를 기존 프로젝트로 가져온 뒤 빌드·다운로드합니다. 프로젝트 루트 대신 보드별 폴더를 선택합니다. 다른 경로에 복제했다면 TC275 디버그 설정의 ELF 경로도 확인합니다.

## 폴더 구성

```text
RC_Car/
├── assets/media/ 최종 모습 사진·시연 영상
├── tc275/       TC275 펌웨어
├── stm32/       STM32 펌웨어
├── tools/       PC 조종·보정 도구
├── simulation/  Webots 시뮬레이션·AI 학습
├── tests/       코드 검증
└── output/      학습 모델·평가 기록·보정 데이터
```

## 상세 문서

- [시뮬레이션과 학습](simulation/webots/README.md)
