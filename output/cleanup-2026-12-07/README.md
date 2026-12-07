# 프로젝트 파일 정리 — 2026-12-07

## 정리 결과

- 최초 불필요 파일6,618개,174.17MiB 삭제. 검증 후 다시 생성된 임시 실행 파일·가짜 보정 데이터12개도 제거했다.
- 대상: TC275/STM32 빌드 중간 파일(.o/.d/.src/.su/.cyclo), 재생성 가능한 PC 실행 파일·DLL, 원본.py가 있는 Python 바이트코드, 테스트용 프로필, 사용이 끝난 find_forward 탐색 코드.
- 루트 .project는 output/legacy-root-2026-11-30/.project와 SHA256이 동일한 이전 ADS 프로젝트 설정이라 제거했다. 현재 tc275/.project와 stm32/.project는 유지했다.
- .gitignore에 생성 파일 규칙을 추가하고 루트 README에 현재 완료 상태와 실행 위치를 정리했다.

## 보존

현재 펌웨어·라이브러리·IDE/CubeMX 설정, 기존 학습 환경의 소스와 패키지, 모든 모델.zip·평가 결과·학습 데이터, 센서/모터/주행 실측 기록, 보고서와 원본 PDF, 역사 기록을 유지했다. 최근 TC275 ELF/HEX/MAP 및 STM32 ELF/MAP 등 최종 산출물도 보존했다. 측정 기록과 모델이 섞여 있으므로 output 전체를 비우지 않는다.

특히 output/motor-calibration-2026-12-01/test_current_motor.c는 AI 검사 입력이므로 유지한다. 웹 시뮬레이션의 재생 설정은 output/webots-preview 모델을 직접 참조하므로 해당 경로를 옮기거나 삭제하지 않는다.

## 검증과 다시 생성

삭제 전후 보존 대상2,283개 파일의 해시를 대조했다. 회귀 검사 후 달라진 것은 두 checks.log뿐이며, 소스·모델·실측 원본·최종 펌웨어 이미지는 동일하다. 아래 순서로 삭제된 검증 실행 파일을 재생성하고 전체 PC 검증을 통과했다.

```powershell
python -B tests/common-drive/run.py
python -B tests/ai-policy/check_active.py
```

개별 PowerShell 검사는 생성 실행 파일을 필요로 하므로 위 첫 명령을 먼저 실행한다. 학습 가상환경에서 현재 모델 c3d0bf53/ppo-continued.zip을 열고19입력·4행동 추론도 통과했다. 추가 학습·MCU 대상 빌드·다운로드는 실행하지 않았다. IDE 중간 파일은 다음 빌드에서, Python 캐시는 다음 일반 실행에서 자동 재생성된다.

## 기록

- plan.json / deleted.json: 최초 삭제 경로·분류·크기·SHA256
- plan-postcheck.json / deleted-postcheck.json: 검사 후 재생성 파일 정리
- protected-files.json: 삭제 전 보존 대상 해시
- regression.log / learning-smoke.log: 검증 결과
- summary.json: 수량 요약

apply-plan.ps1은 이번 고정 목록의 실행 기록이다. 이미 삭제된 파일 목록을 재실행하는 정기 정리 도구가 아니다. 새로 생긴 파일에는 검토 없이 이 목록을 재사용하지 않는다.
