# 브링업 런북 — 보드를 호스트에 물리고 브리지가 살아 있음을 증명하기

| Field | Value |
| ------- | ------- |
| Type | runbook |
| Audience | operators / maintainers |
| Status | active |
| Source of truth | this document (호스트 측 절차·도구) |
| Last reviewed | 2026-07-13 |

## Purpose

플래시가 끝난 보드를 호스트에 연결해 **어디까지 살아 있는지 계층별로 확정**한다.
USB 열거 → 드라이버 바인딩 → EP0 프로토콜 → I2C 버스 순서로 좁혀 들어가므로,
실패해도 "무엇이 죽었는지"가 남는다.

프로토콜 계약 자체는 [`USB_PROTOCOL.md`](USB_PROTOCOL.md)가, 아키텍처와 수용
기준은 [`SPEC_BRIDGE.md`](SPEC_BRIDGE.md)가 소유한다. 이 문서는 **절차만** 다룬다.

## Preconditions

- 펌웨어가 플래시된 ESP32-S3 보드
- Python 3 (호스트 도구용)
- 리눅스에서 `/dev/i2c-*`를 쓰려면 커널 `i2c-tiny-usb` 모듈

## Inputs And Access

- **보드의 네이티브 USB(OTG) 포트** — UART 포트가 아니다. 아래 §"포트" 참고.
- 관리자/root 권한 **불필요** (Windows는 WCID로 WinUSB가 자동 바인딩된다).
- 로그를 보려면 UART 포트에 **동시에** 케이블을 꽂는다 (콘솔은 UART0로 나간다).

### 포트 — OTG에 꽂아야 한다

ESP32-S3는 USB 주변장치가 둘이지만 내부 PHY는 **하나(GPIO 19/20)** 뿐이다.
TinyUSB가 그 PHY를 OTG로 가져가는 순간 USB-Serial-JTAG는 끊긴다.

| 포트 | 역할 | 브리지가 열거되는가 |
| ------- | ------- | ------- |
| **USB (OTG, 네이티브)** | GPIO 19/20 → TinyUSB | **예** |
| UART (USB-serial 칩) | 플래시 / UART0 콘솔 | 아니오 |

호스트에 USB-Serial-JTAG(`303A:1001`)가 보이고 브리지가 안 보인다면, 앱이
TinyUSB를 아직 안 잡았거나 애초에 안 돌고 있는 것이다.

## Procedure

1. **보드를 OTG 포트에 연결한다.**

2. **열거를 확인한다.**

   Linux:
   ```bash
   lsusb | grep 0403:c631
   ```

   Windows (PowerShell):
   ```powershell
   Get-PnpDevice -PresentOnly | Where-Object InstanceId -like '*VID_0403&PID_C631*' |
     Select-Object Status, FriendlyName, InstanceId
   ```
   `Status: OK`여야 한다. `Error`면 §Failure Modes의 "코드 28"을 본다.

3. **호스트 도구 의존성을 설치한다.** (`tools/` 스크립트는 EP0 제어전송만 쓰므로
   커널 I2C 드라이버 없이도 동작한다 — Windows에서도 그대로 돈다.)
   ```bash
   pip install pyusb libusb-package
   ```

4. **스모크테스트** — EP0 왕복, 명령 디스패치, 버스 스캔.
   ```bash
   python tools/bridge_smoketest.py
   ```

5. **디버그 리드백** — 원시 `esp_err_t`, 부팅 셀프테스트 비트, 라인 레벨.
   ```bash
   python tools/bridge_debug.py [addr]     # addr 기본값 0x68
   ```

6. **리눅스 어댑터로서 확인** (커널 드라이버 경로):
   ```bash
   i2cdetect -l                 # 어댑터 목록에 뜨는지
   i2cdetect -y <N>             # 슬레이브 주소
   ```

### 버튼 없이 재플래시하기

브리지가 USB PHY를 점유하면 COM 포트가 사라져 BOOT+RESET 버튼이 필요해진다.
버튼에 손이 안 닿는 보드에서는:

```bash
python tools/bridge_reboot.py     # 칩이 스스로 ROM 다운로드 모드로 재부팅
idf.py flash
```

## Verification

**아무 슬레이브도 안 붙은 정상 상태**의 기대 출력:

```
ECHO        0x1234 -> 3412  OK
GET_FUNC    0x0EFF0009  OK
SET_DELAY   10us (100kHz)  ACKed
scan        nothing responded
```

스캔이 **빈 결과**라는 게 핵심 검증이다. 0x03~0x77을 NAK로 훑고도 유령 장치가 안
나온다는 뜻이고, 이는 "실패한 전송마다 버스 리셋"(CLAUDE.md 불변식)이 실제로
동작한다는 증거다. 리셋이 빠지면 잔여 바이트 때문에 없는 장치가 잡힌다.

`bridge_debug.py`는 이때 이렇게 나온다:

```
SDA / SCL   1 / 1  (idle levels)        # 내부 풀업이 들고 있음
esp_err_t   259  (ESP_ERR_INVALID_STATE (also a plain address NAK))
status      ADDRESS_NAK
```

## Rollback

펌웨어 되돌리기 외에 되돌릴 상태가 없다 (호스트 측 영구 변경 없음).
Windows에서 WinUSB가 끝내 안 붙으면 Zadig로 수동 바인딩할 수 있으나, 그러면
**이 호스트에서는 WCID 자동 인식을 더는 검증할 수 없다** — 마지막 수단으로 남긴다.

## Failure Modes

| 증상 | 원인 | 조치 |
| ------- | ------- | ------- |
| pyusb가 `device 0403:c631 not found` | WinUSB 미바인딩 (Windows) | `Get-PnpDevice`로 `Status`를 본다. `Error`+`ProblemCode 28`이면 아래 행 |
| Windows `ProblemCode 28`, `CompatibleIds`에 `USB\MS_COMP_WINUSB` 없음 | 장치가 MS OS 2.0 compatible ID를 호스트에 못 전달 | WCID 디스크립터 문제. [`USB_PROTOCOL.md`](USB_PROTOCOL.md) §WCID — 비복합 장치는 compat ID가 **디바이스 스코프**여야 한다 |
| `0403:C631`은 없고 `303A:1001`(USB-Serial-JTAG)만 보임 | 앱이 TinyUSB를 안 잡았거나 안 돌고 있음, 혹은 UART 포트에 꽂음 | OTG 포트 확인, UART 콘솔로 부팅 로그 확인 |
| 이름이나 드라이버 판정이 펌웨어를 고쳐도 안 바뀜 (Windows) | Windows가 디바이스 노드에 캐시. 노드 키는 VID/PID/**시리얼** | 시리얼은 eFuse MAC 파생이라 칩마다 다르다. 그래도 막히면 관리자 권한으로 `pnputil /remove-device "<InstanceId>"` 후 재삽입 |
| 스캔에 아무도 응답 안 함 | SDA/SCL 뒤바뀜 / 전원 미인가 / 슬레이브가 SPI 모드 / 주소 불일치 | ⚠️ **SDA/SCL 뒤바뀜은 셀프테스트로 못 잡는다** (두 핀 다 LOW로 끌리므로 통과한다). 물리적으로 바꿔 꽂아 확인 |
| `esp_err_t 259 (ESP_ERR_INVALID_STATE)` | **정상 NAK도 이 코드로 온다.** `i2c_master_transmit()`이 non-`DONE` 결과를 전부 이 코드로 뭉갠다 | 오류가 아니다. 슬레이브가 없는 버스에서는 기대값 |
| 셀프테스트 값이 배선을 바꿔도 그대로 | 셀프테스트는 **부팅 때 한 번만** 돈다 | 보드 전원 재투입(USB 재삽입) 후 다시 읽는다 |
| `ext_pullup=0` | 강한 외부 풀업이 없다는 뜻**까지만** 이다 | 모듈에 풀업이 없는 설계일 수도 있다. 내부 ~45k만으로도 짧은 배선에서는 동작한다. 단, 응답까지 없다면 모듈이 이 두 라인에 안 얹혀 있을 가능성이 크다 |

## Contacts Or Owners

이 저장소 메인테이너.

## Change History

| 날짜 | 변경 |
| ------- | ------- |
| 2026-07-13 | 최초 작성. WCID/WinUSB 바인딩, 셀프테스트 해석, `ESP_ERR_INVALID_STATE`=NAK 함정 반영 |
