# USB↔I2C 브리지 — 펌웨어 스펙

| Field | Value |
| ------- | ------- |
| Type | feature-spec |
| Audience | engineering / QA |
| Status | draft |
| Source of truth | this document |
| Last reviewed | 2026-07-12 |

## 1. 문제 & 목적

많은 호스트(노트북 등)에는 I2C 핀이 없다. ESP32-S3의 네이티브 USB로 **표준 리눅스
I2C 어댑터(`/dev/i2c-N`)** 를 노출해, 호스트가 임의의 I2C 슬레이브를 **코드 수정
없이** 접근하게 한다.

**핵심 원칙 — 브리지는 센서를 모른다 (sensor-agnostic).**

- 펌웨어는 원시 I2C 트랜잭션(주소·읽기/쓰기·바이트열)만 중계한다.
- 슬레이브의 레지스터 맵·전원 모드 시퀀스·레인지/ODR 설정·raw→SI 변환은 **전부
  호스트 드라이버가 소유**한다. 이 저장소 범위 밖.
- 결과적으로 호스트의 I2C 코드는 이 브리지(`/dev/i2c-N`)든 다른 네이티브
  I2C(`/dev/i2c-N`)든 동일하게 동작한다.

## 2. 데이터 경로

```text
[호스트]                                  [ESP32-S3 브리지]           [슬레이브]
user code (smbus/periphery/ioctl)            TinyUSB vendor           I2C device
   │  open /dev/i2c-N                          (i2c-tiny-usb          @ 0xNN
   ▼                                            프로토콜 에뮬)
커널 i2c-tiny-usb 드라이버  ── USB FS ──►  USB 제어전송 → I2C 마스터 ── I2C ─► SDA/SCL
```

USB는 full-speed(12Mbps). 일반적인 소량·주기 폴링에는 대역폭 여유가 크다.

## 3. 하드웨어 인터페이스

### 3.1 USB 측

- ESP32-**S3** 네이티브 USB-OTG, **full-speed**. 외부 USB-시리얼 칩 불필요.
- TinyUSB **vendor-specific 클래스**로 열거 ([`USB_PROTOCOL.md`](USB_PROTOCOL.md)).
- S3는 **USB-OTG**와 **USB-Serial-JTAG** 페리페럴이 별개지만, **내부 USB PHY는
  하나뿐**이고 둘이 같은 패드(GPIO19/20)를 공유한다. TinyUSB가 USB-OTG로 PHY를
  가져가는 순간 USB-Serial-JTAG는 끊긴다 → **콘솔은 UART0로 유지해야 한다**
  (USB-Serial-JTAG 콘솔은 열거되는 즉시 벙어리가 됨).
- 따라서 브리지 동작 중에는 그 USB 포트로 재플래시가 불가능하다. 세 가지 길이 있다:
  **BOOT 누른 채 RESET**(수동), **리부트 벤더 명령**(`tools/bridge_reboot.py`,
  버튼에 손이 안 닿는 보드용), 그리고 그 어느 쪽도 보드를 물리게 두지 않는
  **부팅 시 래치 자동 해제**([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §래치 수명).
- 콘솔이 없으므로 장치 내부 상태는 **디버그 벤더 명령**으로만 관측 가능하다
  (R8, [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §확장 명령: I2C 디버그 판독).

### 3.2 I2C 측 (마스터)

- ESP32 하드웨어 I2C 마스터(`driver/i2c_master.h`). GPIO는 보드에 맞게
  파라미터화(`Kconfig.projbuild` → `sdkconfig.defaults`). 포트는 **0번으로 명시
  고정**한다(`.i2c_port = 0`, `i2c_bus.c`) — 이 보드에서 검증된 구성이다.
  `-1`(auto-select)도 문서상 동작하고 GPIO 매트릭스가 임의 핀으로 라우팅하므로
  포트 선택 자체는 슬레이브와 무관하지만, 여기서 검증된 적이 없어 변수로 끌고 가지
  않는다.
- 기본 핀은 **SDA=GPIO1, SCL=GPIO2** — 브링업 보드(ESP32-S3-N16R8) 기준값이며
  `sdkconfig.defaults`에 명시 고정돼 있다. 다른 보드를 쓰면 이 두 값만 바꾸면 된다.
- 클럭: 시작 **100kHz**, 최대 400kHz(설정 가능).
- 7비트 주소.
- **풀업은 외부(슬레이브 보드 또는 배선)에서 제공하는 것이 원칙이다.** 내부 풀업
  (`CONFIG_BRIDGE_I2C_INTERNAL_PULLUP`)은 ~45kΩ으로 I2C 규격 풀업이 아니다 — 짧은
  배선의 보조 수단이다.
- **그러나 브링업 보드에서는 그 내부 풀업이 유일한 풀업이다.** GPIO 1/2에 외부 풀업이
  없어서, 이 옵션이 꺼지면 두 라인이 플로팅이 되고 모든 전송이 실패한다. 같은 보드의
  같은 MPU6050을 구동하는 레퍼런스 펌웨어도 `enable_internal_pullup = true`로 돈다.
  그래서 이 값은 핀과 마찬가지로 `sdkconfig.defaults`에 **명시 고정**돼 있다 — 생성된
  `sdkconfig`(gitignore 대상)에 이 항목이 꺼진 채 남아 있으면 조용히 죽은 버스가 된다.
- 풀업이 실재하는지는 **부팅 셀프테스트의 bit3**(내부 풀다운을 걸어보는 항목)으로만
  증명된다. 라인 레벨이 HIGH인 것은 증거가 아니다 — 플로팅 패드도 HIGH로 읽힌다
  ([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §확장 명령: I2C 디버그 판독, R8).

### 3.3 전원

- 슬레이브 급전이 필요하고 소비전류가 작다면 ESP32-S3 3.3V 핀으로 겸용 가능.
  로직 레벨이 다르면 레벨 시프터는 배선단 책임(펌웨어 무관).

## 4. 펌웨어 동작 흐름

```text
부팅 → 다운로드-부트 래치 해제 → I2C 마스터 초기화(GPIO, clk, 풀업)
     → USB(TinyUSB) 초기화 → EP0 서비스는 TinyUSB 태스크가 수행
     → 제어전송 디스패치:
         ECHO / GET_FUNC / GET_STATUS → 즉응
         I2C_IO → 플래그대로 START/주소/RW/데이터/STOP 수행, 상태 래치
     → I2C 실패(NAK/timeout/드라이버 거부) → 상태 래치 + **버스 리셋(모든 실패)**
```

**순서가 계약이다.** I2C가 먼저다 — 버스 초기화에 실패하면 USB를 아예 열거하지
않고 멈춘다(`main.c`). 모든 트랜잭션이 조용히 실패하는 장치를 호스트에 물리느니
안 뜨는 게 낫다(R4).

- **다운로드-부트 래치 해제**: `app_main` 진입 즉시 `FORCE_DOWNLOAD_BOOT`를 지운다.
  RTC 도메인 래치라 리셋을 넘어 살아남으므로, 안 지우면 보드가 매 부팅 ROM
  다운로드 모드로 물린다. 상세: [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §래치 수명.
- **재진입 안전**: 모든 처리가 TinyUSB 태스크 단일 컨텍스트에서 직렬 실행된다.
  I2C 계층에 락이 없는 근거가 이것이다.
- **핫플러그**: USB attach/detach 시 지연 세그먼트를 폐기하고 상태를 IDLE로 되돌린다.
- **버스 복구**: 실패한 전송 뒤에는 **예외 없이** 버스를 리셋한다. IDF 드라이버의
  FSM이 NAK를 넘기지 못하기 때문이며, NAK가 정상 워크로드인 이 장치에선 이게 곧
  정확성이다. 상세: [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §실패 후 버스 리셋.
- **write-then-read**: 레지스터 읽기(주소 쓰기 → repeated START → N바이트 읽기)를
  한 조합 트랜잭션으로 지원. 상세는 [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §I2C_IO.

## 5. 요구 (Requirements)

관찰 가능한 동작으로 기술한다.

- R1. 호스트가 **드라이버 설치 없이** 장치를 I2C 어댑터로 인식한다(커널 인트리
  `i2c-tiny-usb` 바인딩).
- R2. 단일 바이트/버스트 읽기·쓰기, write-then-read 조합 트랜잭션을 지원한다.
- R3. 버스트 읽기(N>1)를 한 트랜잭션으로 처리(슬레이브 레지스터 자동 증가 활용).
  **메시지당 최대 255바이트**(레퍼런스 펌웨어 상한, [`USB_PROTOCOL.md`](USB_PROTOCOL.md)
  §메시지 길이 제약). zero-length read는 커널에서 오지 않지만(`I2C_AQ_NO_ZERO_LEN_READ`
  쿼크) raw 호스트는 보낼 수 있어, 가장 가까운 버스 의미인 **probe로 처리**한다
  (`bridge_i2c.c`, [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §메시지 길이 제약).
- R4. 슬레이브 NAK·버스 타임아웃·arbitration-lost를 에러로 보고해 커널이
  `-ENXIO`/`-EIO`를 올리게 한다. **조용히 성공으로 위장 금지.**
- R5. I2C 클럭은 설정 가능(기본 100kHz, 최대 400kHz).
- R6. USB 핫언플러그→재연결 후 자동 복구, 재검출.
- R7. **NAK 이후에도 버스가 정상 동작한다.** 실패한 전송은 다음 전송을 오염시키지
  않는다 — `i2cdetect` 전체 스캔(빈 주소 약 110개 = NAK 110회) 직후에도 실재하는
  슬레이브가 정상 검출되고 읽힌다. 응답한 적 없는 주소가 검출되는 일도 없다.
  IDF 드라이버가 NAK 후 FSM을 오염시키므로 **모든 실패 뒤 버스 리셋**이 구현
  조건이다([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §실패 후 버스 리셋).
- R8. **장치 내부 상태가 호스트에서 관측 가능하다.** 콘솔이 없는 구조(§3.1)이므로,
  마지막 전송의 원시 `esp_err_t`와 SDA/SCL 라인 레벨을 USB로 읽을 수 있어야 한다
  ([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §확장 명령: I2C 디버그 판독). 1바이트
  `STATUS`가 모든 실패를 `NAK` 하나로 뭉개므로, 이것 없이는 배선 문제와 펌웨어
  문제를 호스트에서 구별할 수 없다.

## 6. 성능 요구

- 소량 주기 폴링(수~수십 바이트/샘플, 100Hz급)을 **무손실 지속**.
- 왕복 지연이 폴링 주기를 침범하지 않을 것. 단, **제어전송은 SETUP/DATA/ACK 3스테이지**라
  대량전송보다 트랜잭션당 오버헤드가 크고, i2c-tiny-usb 계열은 본래 저throughput으로
  알려짐. 100Hz·소량 페이로드엔 여유지만 **왕복 지연 실측 필수**(고ODR·대량 버스트 시 병목).
- 장시간(≥30분) 연속 구동에서 버스 에러/누락 0 목표(§8).

## 7. 비범위 (Non-goals, 명시적 제외)

- **UART 브리지 아님** — 이 장치는 I2C 전용.
- **인터럽트 라인 미포함** — 슬레이브 INT 핀은 v1에서 다루지 않는다. 접근은 폴링.
- **단일 버스·단일 마스터** — 멀티플렉싱/버스 스위칭 없음(다중 슬레이브 주소는
  같은 버스에서 정상 지원).
- **센서 로직 없음** — 레지스터/전원모드/변환은 호스트 소유(§1).
- **컴포지트 USB 장치 아님** — 카메라·시리얼 등 다른 인터페이스를 같은 장치에
  얹지 않는다.
- **임의 다중 세그먼트 미지원** — raw `I2C_RDWR`로만 만들 수 있는 write+write,
  다중 no-STOP 세그먼트, STOP 없는 read 등은 정직한 NAK로 거부(무성 위장 금지,
  [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §트랜잭션 실행 모델). SMBus 에뮬 경로
  전체(i2cdetect/i2cget/i2cset/블록 IO)는 지원.

## 8. 수용 기준 (Acceptance Criteria)

리눅스 호스트 + `i2c-tools`로 검증한다. `<N>`=어댑터 번호, `0xNN`=슬레이브 주소.

1. `i2cdetect -l` — 브리지가 I2C 어댑터로 나열됨.
2. `i2cdetect -y <N>` — 연결된 슬레이브 주소가 검출됨. **결과가 재현 가능해야 한다**
   — 스캔을 반복해도 같은 주소 집합이 나오고, 아무것도 없는 주소가 뜨지 않는다
   (R7: 매 패스마다 검출 주소가 달라지면 FSM 오염을 의심).
3. `i2cget -y <N> 0xNN <reg>` — 알려진 레지스터에서 기대값 반환(예: 칩 ID).
   **전체 스캔 직후에도 성공해야 한다**(R7).
4. 호스트 코드가 `/dev/i2c-N`으로 주기 읽기 수행, 유효 데이터 확인.
5. ≥30분 연속 구동에서 I2C 버스 에러/샘플 누락 0.
6. USB 핫언플러그→재연결 후 자동 복구, 재검출.
7. 슬레이브 미응답(장치 분리) 시 커널이 I/O 에러를 올림(조용한 위장 없음).
8. 드라이버 없는 호스트(Windows/pyusb)에서 `tools/bridge_smoketest.py`가 ECHO →
   GET_FUNC → 스캔 → write-then-read → 버스트 읽기 → NAK 판정까지 완주.
9. `tools/bridge_debug.py`의 셀프테스트가 두 핀 모두 `driven_low=0`(핀이 배선 위에
   있다)이고, `ext_pullup=1` **또는** 펌웨어 내부 풀업 ON이라고 보고(R8). 라인 레벨이
   둘 다 1인 것만으로는 통과가 아니다 — 풀업 없는 플로팅 패드도 1로 읽힌다.

## 9. 의존 (Dependencies)

- ESP-IDF v5.x, `esp_tinyusb` 컴포넌트(vendor 클래스), `driver/i2c_master.h`.
- 대상 커널의 `i2c-tiny-usb` 드라이버 — 열거 VID/PID·프로토콜 검증 기준
  ([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §열거, §검증 기준).
- 드롭인 ESP32-S3 포트 없음 → 프로토콜 직접 이식([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §구현 참고).

## 10. 미해결 질문 (Open Questions)

- **R7(NAK 후 버스 리셋) 절반 검증.** 실기에서 슬레이브가 하나도 없는 버스를
  0x03~0x77 전 범위 스캔(≈117 NAK)했을 때 **유령 주소가 하나도 나오지 않고 빈 결과가
  재현**됐다 — FSM 오염이 있었다면 잔여 바이트 때문에 없는 장치가 잡혔을 구간이다.
  다만 **슬레이브가 실제로 검출·판독되는 쪽(§8-2/8-3)은 아직 미검증**이다. 남은 절반.
- **USB 계층은 실기 검증 완료.** 열거, Windows WinUSB 자동 바인딩(WCID), EP0 명령
  디스패치(ECHO/GET_FUNC/SET_DELAY/GET_STATUS), 스캔, NAK 판정 경로까지 실제 보드에서
  확인. 절차와 기대 출력은 [`BRINGUP.md`](BRINGUP.md)가 소유한다.
- 대상 배포 커널의 `i2c-tiny-usb` VID/PID 확정 — `id_table`에 `0x0403:0xc631`,
  `0x1c40:0x0534` 등록 확인됨. 그중 채택할 쌍을 대상 커널에서 최종 검증.
- 400kHz·대량 버스트에서 제어전송 왕복 지연 실측(§6) 및 장시간 안정성.
- 실패마다 버스를 리셋하는 비용이 대량 스캔/고빈도 폴링에서 유의미한지 실측
  (현재 판단: 실패 경로에서만 발생하므로 무시 가능).
