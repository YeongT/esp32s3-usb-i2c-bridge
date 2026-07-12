# 문서 인덱스 — esp32s3-usb-i2c-bridge

| Field | Value |
| ------- | ------- |
| Type | README |
| Audience | engineering |
| Status | active |
| Source of truth | this document (index only) |
| Last reviewed | 2026-07-13 |

이 저장소는 **순수 USB↔I2C 브리지 펌웨어**만 다룬다. ESP32-S3 네이티브 USB를
표준 리눅스 I2C 어댑터(`/dev/i2c-N`)로 노출해, I2C 핀이 없는 호스트가 임의의
I2C 슬레이브를 코드 수정 없이 접근하게 한다.

브리지는 **센서를 모른다(sensor-agnostic)** — 원시 I2C 트랜잭션(주소·R/W·바이트열)만
중계한다. 특정 센서의 레지스터 맵·전원 시퀀스·값 변환 로직은 호스트 드라이버가
소유하며 이 문서 범위 밖이다.

## 문서

| 문서 | 내용 |
| ------- | ------- |
| [`SPEC_BRIDGE.md`](SPEC_BRIDGE.md) | 아키텍처, 데이터 경로, 하드웨어 인터페이스, 범위/비범위, 수용 기준 |
| [`USB_PROTOCOL.md`](USB_PROTOCOL.md) | i2c-tiny-usb 에뮬레이션 계약 — 열거, 제어전송 명령, 기능 비트, 상태 코드, WCID(WinUSB) |
| [`BRINGUP.md`](BRINGUP.md) | 브링업 런북 — 호스트 도구(`tools/`) 사용법, 기대 출력, 실패 모드 |

## 어떤 문서를 볼 것인가

| 상황 | 문서 |
| ------- | ------- |
| 펌웨어가 무엇을 보장하는가, 어디까지가 범위인가 | `SPEC_BRIDGE.md` |
| 호스트가 보내는 제어전송 하나하나의 의미 | `USB_PROTOCOL.md` |
| 보드를 꽂았는데 안 잡힌다 / 스캔이 비어 있다 | `BRINGUP.md` |
| 코드를 고치기 전에 깨면 안 되는 것들 | 저장소 루트 [`CLAUDE.md`](../CLAUDE.md) §Invariants |
