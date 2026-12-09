# ZCU104 Power Measurement Tutorial — Sources

튜토리얼 v1.1의 코드 전용 패키지. 원본 자료집의 상대 경로를 유지한다. 이 패키지는 GitHub 업로드 준비본이며 아직 게시되지 않았다.

**재배포 확인:** Memcopy는 [TRAN VAN DINH의 Zybo Z7-10 프로젝트](https://github.com/vandinhtranengg/zybo_memcopy_accel_interrupt/tree/b23e1e0e042e42bb530a0f152ae5ec0a0c9cf67e)에서 포팅하였다. 원본 라이선스 및 연구실 공개 권한을 확인하기 전 공개 저장소에 게시하지 않는다. 새 라이선스를 임의로 부여하지 않았다.

## 실습 순서

1. 3장: Portable/minimal_ina226.c와 Common의 C/H를 동일 앱에 추가한다. 단독 예제는 BOARD NOT TESTED.
2. 4장: HLS source 및 testbench를 합성하고 IP를 Vivado에 통합한다. memcopy_zcu104의 C/H 3개로 단일 복사 검증 후 memcopy_zcu104_power의 9개 C/H로 별도 앱을 생성한다.
3. 5장: Common과 YOLO의 power_benchmark C/H 및 main 발췌를 참고한다. main_yp_porting.c는 별도 최소 이식 예제이며 BOARD NOT TESTED. YOLO 전체 모델/weights/나머지 앱 소스는 포함하지 않는다.
4. Python/README.md의 분석 명령은 기존 자료집 Results/ 경로 또는 별도 UART 로그를 입력으로 사용한다.

BSP, 생성 드라이버 및 XSA는 사용자의 실제 하드웨어 설정에 맞춰 생성해야 한다. 서로 다른 버전의 동명 소스나 여러 main.c를 한 앱에 혼합하지 않는다.

## 파일 목록

### 03. INA226 공통 드라이버

- [power_monitor.c](Source/Common/power_monitor.c) — `Source/Common/power_monitor.c`
- [power_monitor.h](Source/Common/power_monitor.h) — `Source/Common/power_monitor.h`

### 03. INA226 단독 실습

- [minimal_ina226.c](Source/INA226_Basic/Portable/minimal_ina226.c) — `Source/INA226_Basic/Portable/minimal_ina226.c`

### 04. ZCU104 Memcopy HLS 및 Testbench

- [memcopy_accel.cpp](Hardware/HLS/memcopy_zcu104/memcopy_accel.cpp) — `Hardware/HLS/memcopy_zcu104/memcopy_accel.cpp`
- [memcopy_accel_test.cpp](Hardware/HLS/memcopy_zcu104/memcopy_accel_test.cpp) — `Hardware/HLS/memcopy_zcu104/memcopy_accel_test.cpp`
- [memcopy_accel_tb_data.h](Hardware/HLS/memcopy_zcu104/memcopy_accel_tb_data.h) — `Hardware/HLS/memcopy_zcu104/memcopy_accel_tb_data.h`
- [setup.tcl](Hardware/HLS/memcopy_zcu104/setup.tcl) — `Hardware/HLS/memcopy_zcu104/setup.tcl`
- [xmemcopy_accel_hw.h](Hardware/HLS/memcopy_zcu104/xmemcopy_accel_hw.h) — `Hardware/HLS/memcopy_zcu104/xmemcopy_accel_hw.h`

### 04. ZCU104 Memcopy Bare-metal

- [main.c](Source/Memcopy/memcopy_zcu104/main.c) — `Source/Memcopy/memcopy_zcu104/main.c`
- [memcopy_accel.c](Source/Memcopy/memcopy_zcu104/memcopy_accel.c) — `Source/Memcopy/memcopy_zcu104/memcopy_accel.c`
- [memcopy_accel.h](Source/Memcopy/memcopy_zcu104/memcopy_accel.h) — `Source/Memcopy/memcopy_zcu104/memcopy_accel.h`

### 04. Memcopy 전력 측정 앱

- [main.c](Source/Memcopy/memcopy_zcu104_power/main.c) — `Source/Memcopy/memcopy_zcu104_power/main.c`
- [memcopy_accel.c](Source/Memcopy/memcopy_zcu104_power/memcopy_accel.c) — `Source/Memcopy/memcopy_zcu104_power/memcopy_accel.c`
- [memcopy_accel.h](Source/Memcopy/memcopy_zcu104_power/memcopy_accel.h) — `Source/Memcopy/memcopy_zcu104_power/memcopy_accel.h`
- [memcopy_workload.c](Source/Memcopy/memcopy_zcu104_power/memcopy_workload.c) — `Source/Memcopy/memcopy_zcu104_power/memcopy_workload.c`
- [memcopy_workload.h](Source/Memcopy/memcopy_zcu104_power/memcopy_workload.h) — `Source/Memcopy/memcopy_zcu104_power/memcopy_workload.h`
- [power_monitor.c](Source/Memcopy/memcopy_zcu104_power/power_monitor.c) — `Source/Memcopy/memcopy_zcu104_power/power_monitor.c`
- [power_monitor.h](Source/Memcopy/memcopy_zcu104_power/power_monitor.h) — `Source/Memcopy/memcopy_zcu104_power/power_monitor.h`
- [power_benchmark.c](Source/Memcopy/memcopy_zcu104_power/power_benchmark.c) — `Source/Memcopy/memcopy_zcu104_power/power_benchmark.c`
- [power_benchmark.h](Source/Memcopy/memcopy_zcu104_power/power_benchmark.h) — `Source/Memcopy/memcopy_zcu104_power/power_benchmark.h`

### 05. YOLO 계측 및 이식 예제

- [power_benchmark.c](Source/YOLO/Current_K2/power_benchmark.c) — `Source/YOLO/Current_K2/power_benchmark.c`
- [power_benchmark.h](Source/YOLO/Current_K2/power_benchmark.h) — `Source/YOLO/Current_K2/power_benchmark.h`
- [main_power_excerpts.c.txt](Source/YOLO/Current_K2/main_power_excerpts.c.txt) — `Source/YOLO/Current_K2/main_power_excerpts.c.txt`
- [main_yp_porting.c](Source/INA226_Basic/Portable/main_yp_porting.c) — `Source/INA226_Basic/Portable/main_yp_porting.c`

### 05. Python 로그 분석

- [analyze_yolo_power.py](Python/analyze_yolo_power.py) — `Python/analyze_yolo_power.py`
- [analyze_yolo_power_backbone_legacy.py](Python/analyze_yolo_power_backbone_legacy.py) — `Python/analyze_yolo_power_backbone_legacy.py`
- [analyze_memcopy_power.py](Python/analyze_memcopy_power.py) — `Python/analyze_memcopy_power.py`
- [README.md](Python/README.md) — `Python/README.md`

### 설정 참고

- [ps_axi_settings.json](Hardware/Vivado/Memcopy/ps_axi_settings.json) — `Hardware/Vivado/Memcopy/ps_axi_settings.json`
- [xparameters_excerpt.txt](Hardware/Vivado/Memcopy/xparameters_excerpt.txt) — `Hardware/Vivado/Memcopy/xparameters_excerpt.txt`
- [xparameters_excerpt.txt](Hardware/Vivado/YOLO/xparameters_excerpt.txt) — `Hardware/Vivado/YOLO/xparameters_excerpt.txt`

### 문서에서 이동한 코드 블록

- [튜토리얼 원문 코드 발췌](Tutorial_Code_Excerpts.md) — 전체 블록 보존. 발췌와 예시 코드는 독립 실행 파일이 아니다.
- [SHA256SUMS.txt](SHA256SUMS.txt) — 원본과 복사본의 바이트 무결성 확인.

