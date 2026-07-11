# USB↔I2C 브리지 — 펌웨어 스펙

| Field | Value |
| ------- | ------- |
| Type | feature-spec |
| Audience | engineering / QA |
| Status | draft |
| Source of truth | this document |
| Last reviewed | 2026-07-11 |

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
- 따라서 브리지 동작 중에는 그 USB 포트로 재플래시가 불가능하다. **BOOT 누른 채
  RESET**으로 ROM 다운로드 모드에 들어가면 USB-Serial-JTAG가 되살아나 정상 플래시된다.

### 3.2 I2C 측 (마스터)
- ESP32 하드웨어 I2C 마스터. GPIO는 보드에 맞게 파라미터화(`Kconfig.projbuild` →
  `sdkconfig.defaults`). 포트 번호는 지정하지 않는다(`.i2c_port = -1`, auto-select):
  GPIO 매트릭스가 임의 핀으로 라우팅하므로 I2C0/I2C1 선택은 슬레이브와 무관하다.
- 기본 핀은 **SDA=GPIO1, SCL=GPIO2** — 브링업 보드(ESP32-S3-N16R8, MPU6050 @ 0x68이
  GPIO1/2에 상주)에 맞춘 값이며 `sdkconfig.defaults`에 명시 고정돼 있다. 다른 보드를
  쓰면 이 두 값만 바꾸면 된다.
- 클럭: 시작 **100kHz**, 최대 400kHz(설정 가능).
- 7비트 주소. 외부 풀업은 슬레이브 보드 또는 배선에서 제공(펌웨어 무관).

### 3.3 전원
- 슬레이브 급전이 필요하고 소비전류가 작다면 ESP32-S3 3.3V 핀으로 겸용 가능.
  로직 레벨이 다르면 레벨 시프터는 배선단 책임(펌웨어 무관).

## 4. 펌웨어 동작 흐름

```text
부팅 → USB(TinyUSB) 초기화 → I2C 마스터 초기화(clk, GPIO)
     → 제어전송 서비스 루프:
         ECHO / GET_FUNC / GET_STATUS → 즉응
         I2C_IO → 플래그대로 START/주소/RW/데이터/STOP 수행, 상태 래치
     → I2C 에러(NAK/timeout/arb-lost) → 상태에 기록, 버스 복구(clock pulse/재init)
```

- **재진입 안전**: 한 트랜잭션 처리 중 다음 요청이 겹치지 않도록 직렬화.
- **핫플러그**: USB 재연결 시 상태 머신 초기 복귀. 버스 락업 감지 시 자동 복구.
- **write-then-read**: 레지스터 읽기(주소 쓰기 → repeated START → N바이트 읽기)를
  한 조합 트랜잭션으로 지원. 상세는 [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §I2C_IO.

## 5. 요구 (Requirements)

관찰 가능한 동작으로 기술한다.

- R1. 호스트가 **드라이버 설치 없이** 장치를 I2C 어댑터로 인식한다(커널 인트리
  `i2c-tiny-usb` 바인딩).
- R2. 단일 바이트/버스트 읽기·쓰기, write-then-read 조합 트랜잭션을 지원한다.
- R3. 버스트 읽기(N>1)를 한 트랜잭션으로 처리(슬레이브 레지스터 자동 증가 활용).
  **메시지당 최대 255바이트**(레퍼런스 펌웨어 상한, [`USB_PROTOCOL.md`](USB_PROTOCOL.md)
  §메시지 길이 제약). zero-length read는 오지 않음(커널 쿼크) — 방어적 거부.
- R4. 슬레이브 NAK·버스 타임아웃·arbitration-lost를 에러로 보고해 커널이
  `-ENXIO`/`-EIO`를 올리게 한다. **조용히 성공으로 위장 금지.**
- R5. I2C 클럭은 설정 가능(기본 100kHz, 최대 400kHz).
- R6. USB 핫언플러그→재연결 후 자동 복구, 재검출.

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
2. `i2cdetect -y <N>` — 연결된 슬레이브 주소가 검출됨.
3. `i2cget -y <N> 0xNN <reg>` — 알려진 레지스터에서 기대값 반환(예: 칩 ID).
4. 호스트 코드가 `/dev/i2c-N`으로 주기 읽기 수행, 유효 데이터 확인.
5. ≥30분 연속 구동에서 I2C 버스 에러/샘플 누락 0.
6. USB 핫언플러그→재연결 후 자동 복구, 재검출.
7. 슬레이브 미응답(장치 분리) 시 커널이 I/O 에러를 올림(조용한 위장 없음).

## 9. 의존 (Dependencies)

- ESP-IDF v5.x, `esp_tinyusb` 컴포넌트(vendor 클래스), `driver/i2c_master.h`.
- 대상 커널의 `i2c-tiny-usb` 드라이버 — 열거 VID/PID·프로토콜 검증 기준
  ([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §열거, §검증 기준).
- 드롭인 ESP32-S3 포트 없음 → 프로토콜 직접 이식([`USB_PROTOCOL.md`](USB_PROTOCOL.md) §구현 참고).

## 10. 미해결 질문 (Open Questions)

- 대상 배포 커널의 `i2c-tiny-usb` VID/PID 확정 — `id_table`에 `0x0403:0xc631`,
  `0x1c40:0x0534` 등록 확인됨. 그중 채택할 쌍을 대상 커널에서 최종 검증.
- 400kHz·대량 버스트에서 제어전송 왕복 지연 실측(§6) 및 장시간 안정성.
