# B9 학습 연결과 첫 시범 학습

2026-12-05. Webots 환경을 Gymnasium에 연결하고 PPO **1,024단계** 학습·가중치 저장·재로딩·별도 개발 평가를 실행했다. 학습 연결은 검증했지만 AI 회피 성능은 아직 부족하다. 실제 보드 펌웨어·안전 기준·COM 포트·다운로드는 변경하거나 실행하지 않았다.

## 기본 시나리오의 sensor 정지 원인

기존 seed=7 B7 실행은 23 step에서 정지한다. [정지 진단 결과](../../output/webots-preview/97c09f16/result.json)의 첫 정지 순간은 다음과 같다.

| 채널 | R | F | 유효 | 장애물 상태 | OM 사유 | SC 사유 |
| --- | ---: | ---: | ---: | --- | --- | --- |
| US | 1175 | 1179 | 1 | F | OK | OK |
| IL | 948 | 925 | 1 | U | RANGE(2) | OK |
| IR | 282 | 282 | 1 | F | OK | OK |

왼쪽 IR의 가상 거리는 **0.165512 m**다. 20 cm보다 가까워 실측 범위 밖 가정 곡선으로 계산된 값이며, F925가 `ObstacleMonitor.h`의 IL 상한901을 넘었다. ADC 취득 오류나 CAN 단절이 아니라 **장애물 판정 범위 초과 → AP_SENSOR 차단**이다. 이를 해결했다고 보이게 하려고 ADC를 상한에 맞춰 자르거나 상한을 높이지 않았다. 모델의 가정과 현재 규칙의 한계가 드러난 결과다. 실제 센서가 16.6 cm에서 반드시925를 내는 뜻은 아니다.

`learning_environment.py`는 첫 차단 순간의 요청 행동·직전 출력·원시/필터값·OM/SC 사유·가상 거리·위치를 `stop_diagnostic`에 복사한다. 이후 정지 중 센서값이 바뀌어도 원인을 덮어쓰지 않는다. 진단 정보는 정책 입력에 넣지 않는다.

## 학습 계약

- 관측은 기존 실제 센서 기반19개, 행동은 STOP/FORWARD/LEFT/RIGHT 4개다. `gym_environment.py`가 `Box(0,1,(19,),float32)`와 `Discrete(4)`로 연결한다.
- `training_scenarios.json`은 학습6개·평가6개의 서로 다른 상자 위치를 지정한다. 평가 배치는 학습 수집에 쓰지 않는다. 같은 상자·바닥·센서 가정을 공유하는 개발 평가이며 최종 미학습 시험 코스는 별도로 필요하다.
- 목표는 차체 중심의 세계 X좌표1.2 m 통과다. 지정된 상자 위치의 뒤쪽에 있으며 충돌·경계·센서·행동 차단이 목표보다 우선한다. 목표에 도달하면 출력0, 성공 종료 후 명시적 reset이 필요하다.
- 보상은 `10 × 세계 X 진행량 − 0.01`, 성공 시+5, 안전/물리 실패 시−2다. 제자리 회전으로 보상을 얻지 않도록 차체 방향 이동량 대신 목표 축 진행량을 사용한다. 160 step 시간 제한은 truncated다. 보상 설계의 최적성은 검증하지 않았다.
- 물리 엔진의 정지 중 부동소수점 오차 때문에 동일 seed에서 보상이 약2.3×10⁻¹⁷ 차이 났다. 보상만 소수9자리로 반올림하여 Gymnasium의 스칼라 동일성 검사를 통과했다. 센서·충돌·안전 조건에는 반올림을 추가하지 않았다.
- PPO는 행동을112 ms 단위로 요청하고 기존 C guard는16 ms마다 적용한다. B7 비교는 원래처럼 매16 ms 선택한다. 보상·배치·목표는 같지만 결정 주기는 다르므로 알고리즘만의 완전히 통제된 비교라고 해석하지 않는다.
- Gym의 학습용 reset은 **PC 시뮬레이션 에피소드 초기화**다. 실차 오류 뒤 자동 재출발을 추가한 것이 아니다.

## 설치와 실행

학습 전용 `.venv-learning`을 만들었다. 전역 Python의 기존 CUDA PyTorch는 유지한다. 작은 MLP PPO는 CPU로 실행하며 이번 검증은 GPU VRAM을 요구하지 않는다. [SB3 PPO 공식 문서](https://stable-baselines3.readthedocs.io/en/v2.9.2/modules/ppo.html)도 비영상 PPO의 CPU 사용을 안내한다.

현재 설치·검증한 버전: Python3.13.7, PyTorch2.15.0+cpu, Gymnasium1.4.0, Stable-Baselines3 2.9.2, NumPy2.5.5. 개발판이 아닌 패키지 릴리스를 조회해 선택했고 전이 의존성도 `requirements-learning.lock.txt`에 고정했다. [SB3 설치/API](https://stable-baselines3.readthedocs.io/en/v2.9.2/guide/custom_env.html), [Gymnasium Env API](https://gymnasium.farama.org/api/env/)를 기준으로 구현했다.

프로젝트 루트에서 실행한다. 현재 PC에는 이미 설치되어 있어 재설치할 필요가 없다.

```powershell
# 설치 상태만 확인: 네트워크/설치 없음
& C:/Python313/python.exe -B simulation/webots/setup_learning.py --check

# 학습 연결 재검증: 별도 Webots 인스턴스, 최대300초, 보드 연결 없음
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --training-check
```

다른 PC에서 같은 구성을 만들 때는 `setup_learning.py`를 `--check` 없이 실행한다. Python3.13/Windows를 사용하며 공식 CPU wheel 저장소와 PyPI에 접속한다. 학습 컨트롤러 `runtime.ini`의 Python 경로를 새 저장소 위치에 맞춰 갱신한다. 현재 Webots/GCC 경로는 기존 환경 문서와 같다. 설치 스크립트의 버전 검사 경로는 실행했으며, 설치 자체는 동일 패키지 명령으로 수행했다.

`--training-check`는 현재1024단계의 연결 확인용이며 장시간 본학습 명령이 아니다. 결과·모델은 매번 별도 `output/webots-preview/<ID>`에 남긴다. 임시 월드와 해당 실행 프로세스만 정리하고 기존 Webots 창은 조작하지 않는다.

## 확인한 결과와 남은 작업

[검증 결과](../../output/webots-preview/6cdf795f/result.json), [시범 모델](../../output/webots-preview/6cdf795f/ppo-pipeline-smoke.zip).

- SB3/Gymnasium 환경 검사, 실제 가중치 갱신, 가중치 유한성, 저장 전후 전체 가중치·선택 행동 동일성을 통과했다. PPO 정책은19→32→32→4이며 값 함수는 별도다.
- 학습 seed는20261205다. 결과 JSON에 라이브러리 버전·모델 경로·실행 코드/설정/C 헤더의 SHA-256을 남겼다.
- **AI 성공0/6**: 6~10 step 전진 후 금지된 전진 요청으로 blocked 종료. 회피 성능을 학습했다고 볼 수 없다.
- **B7 성공1/6**: 나머지는 sensor4회, boundary1회였다. 가능한 통과 사례는 있으나 현재 가정 모델과 규칙의 성공률은 낮다.
- 기존 C 센서/IR 검사·생성 파일 일치·Webots17개 정지/잠금 검사도 통과했다. `test_gym_task.py`는 목표 도달 정지, 관측 출력 일치, 안전 차단 우선, 시간 제한, 잘못된 행동, 종료 후 재시작 금지를 검사했다.

시연 화면 작업은 사용자 요청으로 취소하고 관련 파일을 정리했다. 이후 화면 없는 이어 학습에서 실패 행동과 전환 대기150 ms의 영향을 분석하며 회피 성능을 개선하는 단계다. 평가 배치로 직접 학습하거나 통과할 때까지 평가 결과에 맞춰 안전 기준을 바꾸지 않는다. 범위 밖 센서 가정·짧은 실측 기록·동특성 오차가 남아 있으므로 `calibrated_for_training=false`, `training_ready_for_real_car=false`를 유지한다. TC275 C 추론/실행시간/실차 비교는 후속 단계다.


## 화면 없는 이어 학습

시연 작업 취소 후 `watch_learning.py`, 진행 창, 시연 컨트롤러/테스트/안내와 `output/webots-live` 임시 기록을 삭제했다. 이전 시범 모델과 센서/주행 보정 원본은 유지한다.

프로젝트 루트에서 다음 명령으로 기존 시범 모델의 가중치와 optimizer 상태를 불러와 추가 학습한다.

```powershell
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --continue-training --steps 32768
```

기본 시작 모델은 `output/webots-preview/6cdf795f/ppo-pipeline-smoke.zip`(1,024단계)이다. 다른 체크포인트에서 이어갈 때는 `--resume "모델의 절대 경로.zip"`을 추가한다. `--steps`는 추가 단계 수이며128의 배수, 최대131072다. 이번 실행에서는 시뮬레이션 에피소드와 난수 seed를 새로 초기화하므로 이전 실행의 난수 흐름까지 완전히 이어지는 것은 아니다.

`continued_training.py`는 학습 배치6개에서만 데이터를 수집한다. 마지막에 같은 평가 배치6개에서 AI와 B7을 각각 실행한다. 도중 평가 결과로 학습 데이터를 바꾸거나 평가 배치를 학습에 넣지 않는다. 기존 reward·안전 기준은 유지한다.

실행마다 `output/webots-preview/<ID>`에 다음을 기록한다.

- `progress.json`: 누적 단계, 최근100회 평균 보상, 종료 원인, 요청/적용 행동 횟수.
- `episodes.jsonl`: 완료된 에피소드별 보상·길이·배치·종료 원인.
- `checkpoint-<누적 단계>.zip`: 추가8192단계마다 직전 rollout의 optimizer 업데이트까지 반영한 중간 모델.
- `ppo-continued.zip`: 이번 학습의 최종 모델.
- `result.json`: 시작 모델 해시, 추가/누적 단계, 가중치 갱신·유한성·저장/복원 검증, 평가 결과, 코드/설정 해시.

별도 숨김 Webots 인스턴스에서 실행하며 제한 시간은900초다. 창·실차 연결은 필요 없다. 제한 시간 내 완료되지 않으면 최종 모델이 없을 수 있으나 이미 저장된 체크포인트는 유지한다. 새 실행의 모델을 이전 모델 위에 덮어쓰지 않는다.

## 2026-12-05 이어 학습 결과

[결과 JSON](../../output/webots-preview/16e7975c/result.json), [최종 모델](../../output/webots-preview/16e7975c/ppo-continued.zip).

기존 1,024단계 모델에서 32,768단계를 추가해 누적 **33,792단계**를 완료했다. 가중치 갱신·유한성·저장/복원 동일성·단계 수 검증은 통과했지만, 개발 평가 성공은 **AI 0/6, B7 1/6**으로 개선되지 않았다. 기술적 검증 통과는 회피 성공을 뜻하지 않는다.

추가 학습 중 완료된 4,059개 에피소드는 성공0, `blocked` 4,050회, `turn_limit` 9회였다. 평가의 AI 6개 모두 FORWARD 요청 중 US 필터값409~416 mm에서 정지했다. 세 센서의 상태는 모두 FAR/유효였지만 `AP_Guard`가 US≤450 mm의 전진을 금지하기 때문이다. 학습 전체의 blocked 상세 원인을 모두 같다고 단정하지 않는다.

회전 제한은 회전 요청 시작부터1,500 ms이며 전환 대기150 ms를 포함한다. 좌우 변경·STOP으로 초기화되지 않고 실제 FORWARD 적용으로 초기화된다. 무한 회전 방지용이지만 실측으로 최적화된 시간은 아니므로 정상 회피를 제한할 가능성이 있다. 이번 종료 통계만으로 제한이 적절하다고 입증할 수는 없으며, 현재 정책이 회전을 거의 적용하지 않는 점도 함께 고려해야 한다.

현재는 직진 보상·행동 전환 대기·금지 요청 시 즉시 에피소드 종료의 상호작용을 분석할 필요가 있다. 이번 질문/분석에서 안전 기준이나 보상을 변경하지 않았다. 시뮬레이션 가정 검증과 회피 성능 개선이 남아 있으며 실차 적용 준비 상태는 false다.

## 행동 유지 시간과 탐색 설정을 바꾼 이어 학습

직전 모델(누적33,792단계)에서 이어 학습한다. 관측19개·행동4개·보상·센서 주기112 ms·C guard·전환 대기150 ms·회전 한도1,500 ms는 유지한다. 정책의 행동 유지 시간만112→224 ms로 바꾸어, 단일 회전 선택도 전환 대기가 끝난 후 실제 출력으로 이어질 수 있게 한다. 내부 guard 검사는 계속16 ms마다 수행하므로224 ms 동안 안전 검사를 생략하는 방식이 아니다.

탐색을 위한 PPO entropy coefficient는0→0.02로 변경한다. 가중치와 optimizer를 불러오며 모델을 새로 초기화하지 않는다. 시간 제한은160×112 ms에서80×224 ms로 변경하여17.92초를 유지한다. step당 비용−0.01과 할인율은 그대로여서, 같은 벽시계 시간에 대한 누적 비용·할인 효과는 달라진다. 두 설정을 함께 바꾼 실험이므로 성능 변화의 단독 원인을 분리했다고 해석하지 않는다.

```powershell
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --continue-training --resume output/webots-preview/16e7975c/ppo-continued.zip --steps 32768 --action-interval-ms 224 --entropy-coef 0.02
```

시작 모델과 학습 후 모델을 동일한224 ms 환경에서 각각 평가하여 `initial_evaluation`과 `learned_evaluation`에 기록한다. 평가 결과를 학습 데이터에 넣지 않는다. 이 평가는 계속 사용 중인 개발 배치이며 최종 독립 검증은 아니다.

`training-contract.json`과 모델 내부의 `rc_car_contract`에 행동 주기·회차 길이·entropy 설정을 저장한다. 이 모델에서 다음 학습을 이어갈 때는 주기를 생략하면 저장된 주기를 상속한다. 이전 모델에 해당 정보가 없으면 기존112 ms를 사용한다. 모델을 별도 컨트롤러에서 재생할 때도 다음처럼 학습 당시 주기를 전달해야 한다.

```python
interval = getattr(model, "rc_car_contract", {}).get("action_interval_ms", 112)
env = RcCarGymEnv(core, split="evaluation", action_interval_ms=interval)
```

기존112 ms 모델을 불러오는 앞선 재생 예시는 그대로 유효하다. 새 모델을112 ms 환경에 그대로 적용한 결과는 학습 당시 조건의 재현이 아니다. 펌웨어 주기나 안전 기준을 수정한 것은 아니다.

### 실행 결과: 누적66,560단계

[결과 JSON](../../output/webots-preview/605c4f7c/result.json), [모델](../../output/webots-preview/605c4f7c/ppo-continued.zip), [실행 설정](../../output/webots-preview/605c4f7c/training-contract.json).

추가32,768단계 완료. 가중치 갱신·유한성·저장/복원 동일성·설정 보존·단계 수 검증이 모두 통과했다. 단위 검사에서112/224 ms 각각 최대17.92초 유지와 잘못된 주기 거부를 확인했고, 기존 Gym 종료/정지 검사·C 센서 계약·생성 파일 일치도 통과했다. 이전 결과에 기록된 해시와 대조하여 실제 C 안전 헤더와 `learning_environment.py`가 변경되지 않았음을 확인했다.

학습 중 완료된8,176회는 모두blocked, 성공0이었다. 요청32,768회 중 직진32,619회(약99.55%), 좌31회·우74회·정지44회였다. 좌우105개 요청은 모두 step 끝에서 해당 회전 출력으로 관측되어 전환 대기로 출력이 전혀 발생하지 않던 문제는 줄었지만, 직진에 치우친 정책은 개선되지 않았다. 회전 한도 종료는0회다. 이것이 회전 한도가 적절하다는 입증은 아니다.

동일224 ms 조건의 개발 평가에서 시작 모델0/6 → 학습 후0/6, B7 1/6이다. AI는 모든 배치에서US F409~416 mm일 때 직진 요청이 차단됐다. 가중치는 갱신됐지만 결정적 평가 행동과 최종 위치는 동일했다. 탐색 계수0.02와 행동 유지 시간 변경만으로는 회피 성공을 얻지 못했다. 이후에는 단순 추가 반복보다 희소한 회피 경험과 보상 구조를 검토해야 한다. 최종 독립 평가와 실차 적용 준비는 아직 완료되지 않았다.

이 모델에서 같은 설정으로 이어 학습하는 명령은 다음과 같다. 기존 기본 모델 경로는 자동으로 최신 모델을 선택하지 않으므로 `--resume`을 명시한다.

```powershell
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --continue-training --resume output/webots-preview/605c4f7c/ppo-continued.zip --steps 32768
```

## 회피 경험 수집과 보상 v2

직진99.55% 정책에 entropy 설정만 적용해도 성공 경험이 생기지 않아, 학습 배치에서 안전 조건을 만족한 경로를 먼저 찾고 정책의 초기 행동을 지도학습으로 보정한다. 이후 PPO를 계속 적용한다. 새 규칙을 실차에 넣거나 AI 출력 대신 검색 경로를 실행하는 방식은 아니다.

`search_bootstrap.py`는 학습6개 배치에서만 전진0/1/2회 → 좌 또는 우 회전2~6회 → 전진 조합을 시험한다. 각 행동은224 ms이고 모든 시점에 기존 C guard와1.5초 회전 한도가 적용된다. 목표를 통과한 경로 중 할인된 보상이 높은 경로를 배치당최대3개 선택한다. 검색 후보180회와 선택 경로의 센서 잡음 재검사54회, 총234회 중 성공98회였다. 최종 선택 경로18개에서 학습 표본1,042개, 별도 잡음 seed의 확인 표본314개를 얻었다. 후자는 같은 배치와 경로를 공유하므로 독립 주행 평가가 아니다.

정책 입력은 기존19개 센서/출력 관측값이며 경로 번호·시간표·장애물 좌표를 넣지 않는다. 목표 판정과 보상에는 시뮬레이터 위치를 사용한다. 검색 경로의 성공한 관측/행동 쌍만 `bootstrap-data.npz`에 저장한다. 기존 정책의 actor를800회 업데이트하고 critic 가중치는 유지했다. 행동 일치율은 학습79.65%→92.51%, 별도 잡음 표본92.99%였다. 일치율은 주행 성공률이 아니다. PPO의 오래된 optimizer moments는 보상 변경/actor 보정 시 초기화하며, 신경망 전체를 새로 초기화하지 않는다.

보상 `potential_v2`는 시간 비용−0.1/초, 목표 통과+10, 실제 종료 실패−5에 위치 기반 학습 신호를 더한다. 학습 신호는 `gamma × 다음 위치값 − 현재 위치값`(위치값=10×세계X)이며, 목표/실패로 종료되면 다음 위치값을0으로 둔다. 따라서 실패한 부분 주행의 전진 보상이 최종 할인 보상에 남지 않는다. 시간 제한 truncation은 PPO의 가치 추정 bootstrap과 맞추기 위해 위치값을 유지한다. 할인율은 모델의0.99를 사용한다. 보상은 실제 차의 판단 입력이나 안전 기준이 아니다.

단위 검사에서 경로가 달라도 같은 종료 시점/결과의 할인된 위치 보상이 상쇄됨, 실패 주행의 전진 이득 제거, truncation 처리, 시간 비용 비례, 평가 배치의 검색 금지를 확인했다. 기존 Gym 정지/종료·C 센서 계약·생성 파일 일치 검사도 통과했다.

최초 실행 명령:

```powershell
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --continue-training --resume output/webots-preview/605c4f7c/ppo-continued.zip --steps 32768 --reward-profile potential_v2 --bootstrap
```

[예시 수집/지도학습 기록](../../output/webots-preview/5eb739a2/bootstrap-summary.json), [검색 기록](../../output/webots-preview/5eb739a2/bootstrap-search.json), [PPO 추가 학습 전 모델](../../output/webots-preview/5eb739a2/ppo-bootstrap.zip).

이 실행은82,176단계 진행 기록 뒤 종료되어 최종 result/model이 없었다. 종료 원인은 확인되지 않았다. 마지막 저장 모델은74,752단계이며, 그 이후의 미저장 진행은 복구했다고 계산하지 않는다. [중단/복구 기록](../../output/webots-preview/5eb739a2/interruption.json)을 남기고 다음 명령으로24,576단계를 이어간다. 예시 수집과 지도학습은 다시 실행하지 않는다.

```powershell
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --continue-training --resume output/webots-preview/5eb739a2/checkpoint-74752.zip --steps 24576
```

실험의 센서 모델·펌웨어 guard·회전 제한·관측 구성·행동 주기224 ms는 유지한다. 누적 PPO 단계 수에 경로 검색 및800회 지도학습 업데이트를 합산하지 않으며 각각 별도로 기록한다. 이전 v1 보상과 v2 보상의 숫자 크기를 직접 비교해 성능 향상이라고 판단하지 않는다. 통과 횟수와 실패 사유로 비교한다.

### 완료 결과와 추가 미학습 배치 평가

[최종 학습 결과](../../output/webots-preview/bf1a5e3f/result.json), [최종 모델](../../output/webots-preview/bf1a5e3f/ppo-continued.zip), [추가 평가 결과](../../output/webots-preview/ca6125d0/result.json).

74,752단계 체크포인트에서24,576단계를 더 학습하여 누적 **99,328 PPO 단계**를 완료했다. 예시 학습 전66,560단계 모델에서 최종 저장 모델까지 유효하게 이어진 PPO 학습은32,768단계다. 중단 당시 체크포인트 이후의 미저장 진행은 이 수치에 합산하지 않는다. 복구 후 확률적 행동으로 수집한 학습 에피소드는1,150회 중1,037회 성공(90.17%)이었다. 실패는회전 한도30, 행동 차단26, 경계54, 센서1, 시간 제한2회였다.

최종 결정적 정책의 기존 개발 평가 결과는 **6/6 성공**이다. 복구 시작 체크포인트도6/6이었으며, 이 평가에서는 추가24,576단계 전후의 통과 횟수가 같았다. 예시 학습 전 모델은0/6이었으므로 개선은 예시 학습과 초기 PPO 추가 학습을 포함한 전체 과정의 결과다. B7은 동일 배치에서1/6이었다. B7은16 ms마다 행동을 다시 선택하므로 정책만의 완전히 통제된 비교는 아니다.

`policy_evaluation.py`에 기존 학습/개발 배치와 중복되지 않는12개 상자 위치를 고정하고 각각3개 잡음 seed로 검사했다. 이36회 동안 학습/optimizer 실행 없이 모델을 고정했으며, 전후 가중치·PPO 단계 수가 바뀌지 않았음을 확인했다. 결과는 **35/36 성공(97.22%)**, blocked1회, 충돌 종료0회다. 동일한 차체·바닥·상자 형상·센서 모델을 공유하므로 독립적인 실차 검증이나 다양한 장애물 종류 검증은 아니다. 이후 이 결과로 모델을 조정하면 새로운 최종 평가 배치를 별도로 확보해야 한다.

실패는 상자좌표[0.74,0.03], seed50010에서 발생했다. 우회전 후 전진 중 US F1180 mm, IL F770/NEAR, IR F282/FAR 상태에서 직진 요청이 차단됐다. 센서 입력은 모두 유효했으며, 현재 guard가 한쪽 IR이라도NEAR인 전진을 금지한 것이다. 이 평가를 통과시키기 위해 안전 기준이나 가중치를 다시 수정하지 않았다.

가중치 갱신·유한성·저장/복원·주기/보상 설정 보존·단계 수 검증을 통과했다. 실제 C 안전 헤더와 `learning_environment.py`의 해시는 개선 전과 동일하다. 실행 결과의 `source-snapshot` 폴더에 해시를 검증한 코드/설정을 보관했다. 추후 평가 전용 CLI 연결 때문에 작업 폴더의 컨트롤러 파일이 바뀌어도 학습 당시 소스는 이 기록으로 확인할 수 있다.

학습 없이 추가 배치 평가를 재실행하는 명령:

```powershell
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --evaluate-model output/webots-preview/bf1a5e3f/ppo-continued.zip
```

최신 모델을 이어 학습하는 명령(예시 수집은 다시 하지 않음):

```powershell
& C:/Python313/python.exe -B simulation/webots/check_simulation.py --continue-training --resume output/webots-preview/bf1a5e3f/ppo-continued.zip --steps 32768
```

새 모델의 `rc_car_contract`에서224 ms와보상v2를 자동 상속한다. 별도 재생 컨트롤러를 만들 때도 모델을 불러온 뒤 다음 설정을 사용한다.

```python
contract = getattr(model, "rc_car_contract", {})
env = RcCarGymEnv(core, split="evaluation",
    action_interval_ms=contract.get("action_interval_ms", 112),
    reward_profile=contract.get("reward", "world_x_progress_v1"),
    shaping_gamma=model.gamma)
```

센서 실측 범위 밖 응답, 단일 장애물 과제, 주행 동특성 가정이 남아 있어 `training_ready_for_real_car=false`를 유지한다. TC275용 C 추론 변환·일치성·실행시간 검증 및 사용자 보드 시험은 아직 수행하지 않았다.

## 2026-12-06 다중 장애물 확장

장애물 2~3개와 목표 2.4 m 코스를 추가하고 단일 모델에서 32,768단계를 더 학습해 누적 132,096단계를 완료했다. 개발 평가 성공은 학습 전후 3/8로 같고, 추가 배치 평가는 6/24였다. 안전 기준을 유지했으며 대부분의 실패는 경계 이탈이었다. [다중 장애물 구현·검사·학습 결과와 재생 방법](MULTI_OBSTACLE.md)에 상세 기록을 남겼다. 단일 모델의 6/6·35/36 결과를 다중 장애물 성능으로 해석하지 않는다.

## 2026-12-06 주변 장애물과 정지 완화

[SURROUND.md](SURROUND.md)에1중8개·2중20개·3중36개 배치와 학습을 추가했다. 132,096→148,480 저장 체크포인트 이후, 시뮬레이션 전용 `clearance_v1`으로16,384단계를 더 학습해164,864단계를 저장했다. 초기 실행의미저장3,072단계는 제외한다. 개발3/6, 별도12/18이며2·3중 실패가 남았다. 실제 MCU의 가드와 후진 기능은 바꾸지 않았다.

## 2026-12-07 교차 3중 장애물 학습

[교차 배치·출발 행동·평가 기록](STAGGERED.md). 총32개 장애물을3중으로 교차 배치하고, 직선 탈출 불가와 통과 경로의 차체 주변 여유약8.7cm를 검증했다. 누적214,016단계 모델은 개발6/6, 별도15/18(교차9/12, 빈 공간6/6)을 통과했다. 전체 평가에서 처음8개 행동은 직진이다. 별도 배치1개에서 근접 IR 무효 정지가 남았다. `proximity_v2`는 시뮬레이션 전용이며 회전 시간 제한을 제거하고 근접 긴급 정지와 센서 고장 정지를 구분한다. 실제 펌웨어 기준은 유지한다. Webots에서 `rc_car_staggered_replay.wbt`를 열고 실행→3D 화면 클릭→A로 재생한다.
