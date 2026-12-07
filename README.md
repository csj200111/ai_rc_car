# RC Car — TC275 + STM32

2026-11-29부터 두 보드의 최신 펌웨어를 이 폴더 안에서 함께 관리한다.

## 현재 완료 상태 (2026-12-07)

TC275의 AI+규칙 보조 방식으로 전진·좌회전·우회전·정지를 수행한다. 사용자 실차 확인으로 기본 연속 회피와 수동 정지, 후진 롤백 후 기존 동작 확인을 마쳤다. 후진 기능은 제외했고 모델은19입력·4행동을 유지한다. 무선 STOP CHECK의 유실 복구 경로는 PC 검증을 통과했으며 실차에서 재시도가 발생한 검증은 아직 없다.

- 실행: `tools/tc275-hc12-console.ps1 -WirelessOnly -AutoContinuous` → Ready 후 A, 정지 S, 종료 Q.
- 사용 절차·최근 결과: [바닥 AI 시험 기록](docs/ai-floor-trial.md).
- 소스는 `tc275/`, `stm32/`에서만 관리한다. 루트는 IDE 펌웨어 프로젝트가 아니다.
- [파일 정리 결과](output/cleanup-2026-12-07/README.md): 중간 빌드 파일·캐시·검증용 실행 파일을 정리했다. 학습 모델·실측 자료·보고서·최종 ELF/HEX는 유지했다. 아래 날짜별 내용은 이전 단계의 기록을 포함한다.

```text
RC_Car/
├── tc275/       TC275 LITE KIT / AURIX Development Studio
├── stm32/       NUCLEO-F103RB / STM32CubeIDE
├── tools/       PC 콘솔·센서 기록 도구
├── simulation/  Webots 가상 차량·향후 AI 학습
├── tests/       PC 검증
├── docs/        설계·배선·시험 기록
└── output/      측정값·검증 결과·이관 기록
```

| 대상 | 앞으로 수정할 위치 | IDE 프로젝트 이름 |
| --- | --- | --- |
| TC275 | [tc275/Cpu0_Main.c](tc275/Cpu0_Main.c) 및 같은 폴더의 헤더 | `TC275_test` |
| STM32 | [stm32/Core/Src/main.c](stm32/Core/Src/main.c), `Core/Inc`, `.ioc` | `RC_Car_F103RB` |

폴더 이름과 IDE 프로젝트 이름은 다르다. 기존 빌드 구성·출력 파일명·CubeMX 설정을 유지하기 위해 프로젝트 이름은 바꾸지 않았다. 각 보드는 자신의 라이브러리와 빌드 설정을 포함한 독립 프로젝트다.

현재 핀·브레드보드 배정은 [배선 대장](docs/current-wiring.md)에서 관리한다. 새 위치를 배정하거나 배선을 변경할 때 이 문서를 먼저 확인하고, 예약·연결 완료 상태와 변경 이력을 함께 갱신한다.

이전 B9 단계에서는 [Webots 기본 차량 모델](simulation/webots/README.md)을 구성했다. 실측 치수와 배터리 포함 1 kg을 반영했고 PC에서 전진·좌우 회전·정지 시험을 통과했다. 센서 배치도 사용자 보고값으로 반영했고 [센서·학습 환경 연결](simulation/webots/ENVIRONMENT.md)을 검증했다. [B9 시간 제한 주행 측정](docs/b9-motion-measurement.md)의 전진 84 cm·좌 약 100°·우 약 110~120°에 맞춰 [1차 주행 응답 보정](simulation/webots/MOTION_FIT.md)을 완료했다. [교체 후 IR 20~50 cm 응답](simulation/webots/IR_RESPONSE.md)과 표본 흔들림도 반영했다. 범위 밖 센서 응답·다른 조건의 동특성은 미확정이다. [회피 예시 학습·PPO 누적 99,328단계 학습](simulation/webots/TRAINING.md)과 저장/재로딩 검증을 완료했다. 개발 평가 AI6/6, B7 1/6이며 추가 미학습 배치12개×잡음3회 평가에서35/36을 통과했다. 남은1회는 왼쪽 IR 근접 상태의 직진 요청으로 안전차단됐다. 단일 장애물 시뮬레이션 결과이며 실차 적용 단계는 아니다. [B7 규칙 기반 회피](docs/b7-rule-avoidance.md)는 사용자 실물 시험 성공 보고, [B8 보정값 영구 저장](docs/b8-calibration-storage.md)은 사용자 전원 재시작 후 CAL 복원 및 NVM V1 D0 E0 확인까지 받았다. 펌웨어 통합 PC 검증은 `tests/common-drive/run.py`이며 대상 빌드·다운로드는 사용자가 진행한다.

**앞으로는 `tc275`와 `stm32`만 펌웨어 수정 대상으로 사용한다.** 루트의 과거 TC275 프로젝트는 정리했다. 이전 애플리케이션·설정은 `output/legacy-root-2026-11-30`에 기록용으로 보관하며, 중복 라이브러리와 생성 빌드 파일은 삭제했다. 이전 외부 폴더 `C:\Users\csj20\AURIX-v1.10.40-workspace\TC275_test`, `C:\stm32\RC_Car_F103RB`는 원본 보존용으로 남겨 두었다. 새 폴더와 자동 동기화되지 않는다.

## IDE 경로 전환 — 각 IDE에서 한 번

현재 IDE는 기존 외부 경로에 연결되어 있으므로 파일 복사만으로 빌드 대상이 바뀌지는 않는다. 빌드·다운로드는 사용자가 수행한다.

1. 진행 중인 디버그 세션을 종료하고, 아직 저장하지 않은 편집 내용이 있다면 새 폴더와 비교해 반영한다. ADS에 루트의 과거 `RC_Car` 프로젝트 등록이 남아 있으면 워크스페이스 등록만 제거한다. 루트는 이제 두 펌웨어를 담는 상위 폴더이며 빌드 프로젝트가 아니다.
2. ADS의 기존 `TC275_test`, CubeIDE의 기존 `RC_Car_F103RB`는 **워크스페이스 등록만 제거**한다. Delete 대화상자의 **디스크의 프로젝트 내용 삭제 옵션은 체크하지 않는다.** 이름이 같으므로 단순히 Close만 하면 새 프로젝트를 같은 워크스페이스로 가져올 수 없다. 기존 등록을 유지하려면 각 IDE에서 별도의 빈 워크스페이스를 사용해도 된다.
3. 각 IDE에서 `File → Import → General → Existing Projects into Workspace`로 아래 폴더를 지정한다. **Copy projects into workspace는 해제**하여 이 폴더를 직접 사용한다. 루트 전체가 아닌 보드별 폴더를 선택한다.

   - ADS: `C:\Users\csj20\AURIX-v1.10.40-workspace\RC_Car\tc275`
   - STM32CubeIDE: `C:\Users\csj20\AURIX-v1.10.40-workspace\RC_Car\stm32`

4. 프로젝트 `Properties → Resource → Location`에서 위 경로인지 확인한다. ADS에서는 기존 `TriCore Debug (TASKING)`, CubeIDE에서는 `Debug` 구성을 선택하고 새 위치에서 빌드한다.
5. 디버그 시 새 프로젝트 안의 `.launch`를 선택하고 새 빌드의 ELF 경로를 확인한다. TC275는 `tc275/TriCore Debug (TASKING)/TC275_test.elf`, STM32는 `stm32/Debug/RC_Car_F103RB.elf`가 대상이다. IDE에 남은 기존 절대 경로의 실행 구성을 사용하지 않는다.

2026-12-03 빌드 보완: `tc275/makefile.defs`는 로컬 애플리케이션 헤더 변경 시 TASKING의 CPU0 컴파일·어셈블 단계를 다시 실행하도록 의존성을 보완한다. 이 파일은 생성 빌드 폴더 밖에서 유지하며, 새 애플리케이션 헤더를 추가할 때 목록도 갱신한다. [반복 E2 분석과 검증](docs/hc12-wireless-test.md)을 참고한다.

## 이관 범위와 검증

- 실제 사용 중인 두 프로젝트에서 소스·iLLD/HAL·시작 코드·링커 스크립트·IDE/CubeMX 설정을 복사했다. 펌웨어 동작 코드는 변경하지 않았다.
- 기존 `Debug`, `TriCore Debug (TASKING)` 등의 생성 파일·ELF·오브젝트는 복사하지 않았다. 새 위치의 첫 빌드에서 생성한다.
- TC275 `.launch`의 실행 경로와 메모리맵을 새 위치에 맞췄다. 2026-12-01 확인 결과 ADS 플래시 런처가 `${workspace_loc:/TC275_test}` 구문을 지원하지 않아, 실행 경로 두 항목은 실제 ELF 절대 경로로 수정했다. 프로젝트를 다시 옮기면 이 경로도 갱신해야 한다.
- 이관 당시 루트 ADS 설정에 하위 폴더 빌드 제외를 적용했고, 2026-11-30 정리에서 루트 프로젝트 자체를 기록 폴더로 옮겼다. 이제 빌드는 `tc275`와 `stm32`의 설정만 사용한다. 이관 전 설정은 `output/project-layout-2026-11-29/root.cproject.before`에 남아 있다.
- TC275 548개, STM32 96개 파일의 복사 및 SHA256을 대조했다. 변경을 의도한 `.launch`를 제외한 복사 파일은 원본과 동일하다. XML 구문과 두 보드의 CAN 공통 프로토콜 헤더 일치를 확인했다.
- 전체 파일 목록·원본/최종 해시는 `output/project-layout-2026-11-29/manifest.json`에 보관한다. 이관 스크립트는 기존 목적지 덮어쓰기를 막는 일회용 기록이다.
- **IDE 가져오기·대상 빌드·다운로드·실물 동작은 아직 확인하지 않았다.**

과거 문서와 `output`의 시험 스크립트에는 당시 외부 경로가 남아 있다. 이력은 보존하되, 현재 소스 경로는 이 문서와 `AGENTS.md`를 우선한다. 기존 콘솔의 실행 경로는 바뀌지 않는다.

다중 장애물 2~3개 코스도 추가했다. 누적 132,096단계 모델의 개발 평가는 3/8, 추가 평가는 6/24로 아직 개선이 필요하다. [다중 장애물 결과와 직접 재생 방법](simulation/webots/MULTI_OBSTACLE.md)을 참고한다.

## 주변 장애물 학습 추가 (2026-12-06)

[1중·2중·3중 원형 장애물과 정지 완화 실험](simulation/webots/SURROUND.md)을 추가했다. 저장 모델은164,864단계이며 별도 평가12/18(1중6/6, 2·3중각3/6)이다. `simulation/webots/worlds/rc_car_surround_replay.wbt`에서3중 배치로 재생을 시작한다. `clearance_v1`은 시뮬레이션 전용으로 전진 차단450→300mm와 회복 가능한 행동 거절을 실험하며, 실제 TC275 정지 기준은 변경하지 않았다.

## 2026-12-07 교차 3중 장애물 학습

[교차 배치·출발 행동·평가 기록](simulation/webots/STAGGERED.md). 총32개 장애물을3중으로 교차 배치하고, 직선 탈출 불가와 통과 경로의 차체 주변 여유약8.7cm를 검증했다. 누적214,016단계 모델은 개발6/6, 별도15/18(교차9/12, 빈 공간6/6)을 통과했다. 전체 평가에서 처음8개 행동은 직진이다. 별도 배치1개에서 근접 IR 무효 정지가 남았다. `proximity_v2`는 시뮬레이션 전용이며 회전 시간 제한을 제거하고 근접 긴급 정지와 센서 고장 정지를 구분한다. 실제 펌웨어 기준은 유지한다. Webots에서 `rc_car_staggered_replay.wbt`를 열고 실행→3D 화면 클릭→A로 재생한다.

## 2026-12-07 무작위 회피 평가·TC275 추론 연결

[최신 모델과 평가 결과](simulation/webots/RANDOMIZED.md). 누적263,168단계에서 추가 학습을 종료했다. 새 장애물 평가18/72→33/72, 빈 공간12/12이며 실패는 남아 있다. 기존 코스는9/12→8/12이고 출발 시1회 우회전 요청도 남아 있어 완전 개선으로 보지 않는다. C/Python21,165입력의 행동이 일치했다. TC275 기본값은 AI 관찰 모드이며 실제 빌드·다운로드·실행 시간·주행 검증은 아직이다. [보드 시험 절차](docs/ai-board-validation.md)에 RR 미교체 상태와 다음 단계를 기록했다.

2026-12-07 후속 보드 확인: 관찰 모드에서 최대 추론약0.461ms, 오류0, 전방 근접 차단과 FAR 복귀를 사용자 화면으로 확인했다. 현재 소스는 띄운 시험용 `AI_DRIVE_MODE=2`이며, 이 변경을 적용하려면 TC275 재빌드·다운로드가 필요하다. [첫 AI 구동 시험](docs/ai-board-validation.md)을 따른다.

## 2026-12-07 바닥 AI 시간 제한 시험 준비

[바닥 AI 시험 절차](docs/ai-floor-trial.md). 현재 연속 시험은 PC 콘솔 `-AutoContinuous`로 A 시작, S/Q 정지, H → Ready → A 재시작을 지원한다. 시간 제한 시험은 `-AutoTrial -DurationMs 1000`을 사용한다. 두 모드는 함께 사용할 수 없다. 결과·보드 응답은 `output/ai-floor-trials`에 저장하며 AI 모드2를 사용한다. 최신 40cm 차단 보완(AI+규칙 보조)과 번호가 붙은 정지 확인(STOP CHECK)을 적용하려면 TC275 재빌드·다운로드가 필요하다. 센서·장애물·통신 만료·연속 회전 안전 정지는 유지한다.
