# B9 센서·학습 환경 준비

2026-12-05. 실측 형상·질량·센서 배치와 `reset/step` 환경을 연결했다. **제한된 주행·IR 실측값을 반영한 개발용 환경**이다. [별도 Gymnasium 어댑터와 PPO 시범 학습](TRAINING.md)을 추가했다. 이 문서의 A키 시연은 계속 B7 규칙이며 AI를 실행하지 않는다. 보드 펌웨어 변경·다운로드·COM 접속은 하지 않는다.

## 사용자가 보고한 센서 위치

기준은 감지면 중심이다. X는 차체 중심에서 전방, Y는 좌측, 높이는 바닥 기준이다. PROTO의 Z는 축 중심 기준이므로 바닥 높이에서 바퀴 반지름 32.5 mm를 빼서 생성한다.

| 센서 | X | Y | 바닥 높이 | 수평 방향 |
| --- | --- | --- | --- | --- |
| US | 152.5 mm | 0 mm | 50 mm | 정면 |
| IL | 137.5 mm | +62 mm | 55 mm | 약 +30° (11시) |
| IR | 137.5 mm | −62 mm | 55 mm | 약 −30° (1시) |

US는 차체 앞끝에서 15 mm 돌출, IR은 US보다 15 mm 뒤다. 최초 보고한 US–IR 끝 간격 20 mm는 중심 간격 62 mm와 구분해서 `vehicle.json`에 기록했다. 정확한 각도와 상하 기울기는 미측정이며 상하 기울기는 0으로 가정한다. 새 MCU 핀·전기 배선 배정은 없다.

## 실행

Webots에서 `simulation/webots/worlds/rc_car_learning.wbt`를 열고 실시간 실행 → 3D 화면 클릭 → 영어 입력으로 조작한다.

- `A`: 기존 B7 규칙을 호출하는 기준 동작 시작. AI가 아니다.
- `S` 또는 `0`: 정지 후 잠금.
- `R`: 같은 seed=7의 배치로 초기화하고 정지 유지. 다시 `A`를 눌러야 시작한다.

초기 모델은 전진→회전 후 `turn_limit`으로 정지했다. 실측 이동량으로 1차 보정한 현재 모델은 seed=7에서 23 step 뒤 `sensor`로 정지했다. 오류 차단 결과이며 회피 완주 성공은 아니다. IR 20~50 cm는 기존 실측 자료를 반영했으며 그 밖은 가정이다. 기존 안전 제한을 우회하지 않는다. 기존 `rc_car.wbt`의 W/J/E/S 수동 확인은 그대로 사용할 수 있다.

## 구성과 입력 계약

- `firmware_bridge.c/.py`: 실제 `tc275/SensorCanProtocol.h`, `ObstacleMonitor.h`, `AvoidancePolicy.h`를 호스트 DLL로 컴파일한다. 두 보드의 센서 프로토콜 헤더가 다르면 실행을 거부한다. 헤더·C 소스 해시별로 `output/webots-host`에 보관한다. TC275 대상 빌드가 아니다.
- `learning_environment.py`: Webots 내부에서 `reset(seed)`와 `step(action)`을 제공한다. 반환은 `(observation, reward, terminated, truncated, info)`이며 이 코어를 감싸는 `gym_environment.py`가 Gymnasium/SB3 연결을 제공한다.
- `environment_config.json`: IR 원시 표본 재추출·범위 밖 처리·간격·길이 설정. `ir_response.py`와 `ir_profile.json`이 [교체 후 실측 IR 응답](IR_RESPONSE.md)을 제공한다. `calibrated_for_training=false`를 유지한다.

입력 벡터 v1은 다음 순서의 **19개 값**이다.

1. 필터값 3개: US/4000, IL/4095, IR/4095. IR은 ADC count이며 거리로 해석하지 않는다.
2. 유효 여부 3개: US, IL, IR.
3. 장애물 상태 9개: 각 US, IL, IR의 U/N/F one-hot.
4. 직전 적용 행동 4개: STOP/FORWARD/LEFT/RIGHT one-hot.

정책 입력에는 좌표·회전각·장애물 위치·완벽한 가상 거리를 넣지 않는다. `info`의 배치 좌표는 진단용이며 학습 코드에서 관측에 합치지 않는다. 실제 보드의 동일 전처리와 C 추론은 후속 구현 대상이다.

행동은 정수 `0=STOP, 1=FORWARD, 2=LEFT, 3=RIGHT`다. 좌/우 회전은 각각 반대쪽 두 바퀴만 구동한다. 현재는 [60% 주행 응답 보정](MOTION_FIT.md)의 행동별 등가 속도를 사용한다. 이는 실제 축 속도나 PWM 변환 곡선을 측정한 결과는 아니다.

## 센서와 안전 조건의 재현 범위

가상 거리 → mm/부분 실측 ADC 변환 → 실제 C의 `SC_Publish` 3개 중앙값 → 패킷 인코딩/수신 → `SC_Reason` → `OM_Step` → `AP_Guard` 순서다. 범위·히스테리시스·3개 새 표본 FAR 확인·500 ms 갱신 만료는 기존 C를 사용한다. repeated read로 FAR 확인 횟수를 늘리지 않는다.

US/IR 거리 센서 자체는 일반 가상 센서다. IR 20/30/40/50 cm의 원시 ADC 분포는 교체 후 CSV 8개에서 가져오며 사이 거리는 보간한다. 범위 밖은 가정값으로 표시하거나 무효 처리할 수 있다. 10 cm 미만 IR은 이 모델에서 무효로 처리한다. 물체 재질·사각·반사·초음파 무반사·실제 지연을 재현하지 않는다. 센서가 끝 범위 2 m를 반환할 때의 FAR 처리 역시 가상 모델 가정이다.

실물 STM32는 초음파와 두 ADC를 순차 측정한 뒤 100 ms를 기다린다. 환경은 16 ms 물리 간격에 맞춘 **112 ms**로 세 채널을 함께 갱신한다. CAN 하드웨어·heartbeat·송신 스케줄·UART lease는 에뮬레이션하지 않는다. `link=False`는 단절 주입 신호다.

외부 정책 행동은 112 ms 유지하되 16 ms마다 센서 상태와 C guard를 검사한다. 행동 전환 대기 150 ms와 회전 제한 1500 ms는 C 헤더의 상수를 읽어 적용한다(물리 tick 단위로 올림). 회전 방향을 바꾸거나 STOP을 끼워 넣어도 회전 예산을 초기화하지 않으며 실제 전진 적용 때만 초기화한다. B7 기준 실행은 `AP_Select`를 매 tick 다시 호출한다. `AP_Step` 전체나 TC275 주변장치 서비스의 주기 정확성을 검증한 것은 아니다.

센서/통신 오류·금지 행동·회전 제한·충돌·바닥 경계 초과는 episode를 종료하고 출력을 해제한다. 종료 후 `step`은 오류를 내며 명시적 reset이 필요하다. 기본 200 step 시간 제한은 `truncated=True`다. 자동 재출발은 없다.

## 보상과 배치

seed로 정면 상자 위치를 바꾸고 같은 seed 재실행을 검증한다. 아직 복잡한 코스·학습/평가 배치 분리는 없다. 보상 초안은 차체 정면 방향 이동거리×10 − step 비용 0.005 − 종료 패널티 1이다. 이 보상으로 유용한 정책이 학습된다는 검증은 아직 없다.

좌표·자세는 보상과 종료 판단에만 사용한다. 충돌 종료는 차체와 단일 상자의 평면 사각형 겹침으로 보수적으로 판단한다. 범용 접촉 센서나 다양한 물체 형상을 지원하는 충돌 판정은 아니다.

## 검증

프로젝트 루트에서 실행한다. 추가 학습 패키지 설치 없이 기존 Python/Webots와 `C:/msys64/ucrt64/bin/gcc.exe`로 실행한다. 호스트 컴파일러 경로는 `HOST_CC` 환경변수로 바꿀 수 있다.

```powershell
& C:/Python313/python.exe -B simulation/webots/generate.py --check
& C:/Python313/python.exe -B simulation/webots/build_ir_profile.py --check
& C:/Python313/python.exe -B simulation/webots/test_ir_response.py
& C:/Python313/python.exe -B simulation/webots/test_sensor_contract.py
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --learning
```

2026-12-05 IR 반영 후 검사는 `output/webots-preview/102c4b7c/result.json`의 17개 항목을 통과했다. 실측 범위 밖 무효 모드에서 정지하는 검사도 포함한다. 기본 episode는 23 step 후 `sensor`로 정지했으며 회피 완주 결과는 아니다.

이전 사용자 센서 배치 반영 후 결과: `output/webots-preview/6973801f/result.json`. 19개 입력, 초기 정지, 전진, 동일 seed 재현, 센서 오류/갱신 중단/통신 단절/근접 차단과 재시작 잠금, 회전 제한, 시간 제한, 잘못된 행동 차단, B7 전진·회전 진입을 통과했다. 기준 episode는 27 step 뒤 회전 제한으로 종료했다. 호스트 계약 시험에서는 중앙값 준비·ADC rail·같은 순번 재조회·500 ms 만료도 확인했다.

시간 제한 무선 측정(로컬 문서 `docs/b9-motion-measurement.md`)의 세 이동량을 받아 [1차 주행 응답 보정](MOTION_FIT.md)을 완료했다. 교체 후 IR 기록 검토와 20~50 cm 응답·표본 흔들림 반영도 완료했다. [범위와 한계](IR_RESPONSE.md)를 유지하면서 [학습 라이브러리 버전 고정·학습/평가 배치 분리·시범 학습](TRAINING.md)을 완료했다. 다음은 회피 성능 개선이며 TC275 C 추론은 후속 단계다.
