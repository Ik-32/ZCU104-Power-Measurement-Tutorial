# 기존 전력 분석 코드

| 파일 | 입력 및 출력 | 패키지 |
|---|---|---|
| `analyze_yolo_power.py` | `WINDOW`/14-column raw/`SUMMARY` 및 지원되는 비교 행. `run_summary.csv`, `backbone_comparisons.csv`, raw가 있으면 선택적 PNG | CSV 모드는 표준 라이브러리, 그래프는 matplotlib |
| `analyze_yolo_power_backbone_legacy.py` | 구형 Backbone 로그를 읽는 당시 버전. 같은 명령행 옵션 사용 | 위와 같음 |
| `analyze_memcopy_power.py` | 원본 Memcopy UART 로그 한 개 이상. 구간별 통계, ON/OFF 차이 및 주기별 실측이 있을 때 CSV/PNG | matplotlib, Python 표준 라이브러리 |

```powershell
python Python/analyze_yolo_power.py Results/YOLO/YOLO_PRE_NECK_HEAD_FPGA_POWER_BASELINE_2026-12-03_UART.txt --out ./yolo_analysis --csv-only
python Python/analyze_memcopy_power.py ./memcopy_on100_uart.txt ./memcopy_off_uart.txt --out ./memcopy_analysis
```

첫 명령을 복사본으로 실행해 54 window와 6개 Backbone 쌍을 확인했다. 12월 3일의 파생 Raw CSV는 원본에서 실제 수신한 숫자 행에 `window_id,scope,target_mode,source_line`을 붙인 것이다. 각 창의 timestamp가 다시 0 근처부터 시작하므로 window를 독립적으로 그린다. 두 번째 명령에 필요한 Memcopy UART는 이 자료집에 없다. `reported_summary.csv`는 기존 요약으로 위 UART parser의 입력이 아니다.

기존 YOLO 스크립트의 쌍 비교 출력은 Backbone에 초점을 맞춘다. 최신 Full YOLO UART에 raw가 없으면 power-time 그래프를 생성할 수 없다. Full YOLO 원본이 확보되면 `K_MEAN_RATIO`, `K_POWER_MEAN`, `PAIR` 및 `K2_PERFORMANCE` 상태를 함께 검토한다. 이 자료집은 신규 가속기 최적화나 새 분석 기능을 추가하지 않는다.
