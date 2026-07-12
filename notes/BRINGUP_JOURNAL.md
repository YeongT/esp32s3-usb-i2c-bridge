# 브링업 저널 — 실제로 무엇에 막혔고 무엇이 헛다리였는가

| Field | Value |
| ------- | ------- |
| Type | journal (history) |
| Audience | maintainers |
| Status | active |
| Source of truth | **아님.** 현재 동작과 근거는 [`docs/`](../docs/README.md)가 소유한다 |
| Last reviewed | 2026-07-13 |

이 문서는 **경위 기록**이다. 결론만 필요하면 읽지 말 것 — 결론은 전부 `docs/`와
`CLAUDE.md`에 반영돼 있다. 여기 남기는 이유는 하나: **버려진 가설도 정보**이기
때문이다. 같은 증상을 다시 만났을 때 "이건 이미 아니라고 밝혀졌다"를 알면 몇 시간을
아낀다.

---

## 1. 빌드가 안 됨 — GCC 내부 오류

```
esp_lcd/rgb/esp_lcd_panel_rgb.c: In function 'rgb_panel_draw_bitmap':
during RTL pass: ira
internal compiler error: Segmentation fault
```

**헛다리로 갈 뻔한 곳:** 툴체인 손상, IDF 재설치. (IDF 저장소의 git 서브모듈이 깨져
`IDF_VER=-128-NOTFOUND`가 찍히고 있어서 더 그럴듯해 보였다.)

**실제:** 우리는 `esp_lcd`를 **쓰지도 않는데 컴파일하고 있었다.** ESP-IDF는
`COMPONENTS`를 지정하지 않으면 IDF 트리의 모든 컴포넌트를 빌드한다. 링크도 안 하는
코드에서 컴파일러가 죽고 있었던 것.

**해결:** `CMakeLists.txt`에서 `set(COMPONENTS main)`. 빌드 시간도 크게 줄었다.

**함정:** `-- Minimal build - OFF` 메시지는 이것과 **무관**하다. 그건 별개의
`MINIMAL_BUILD` 프로퍼티를 보고 찍는 것이고, `COMPONENTS`가 우선한다. 실제 확인은
`-- Components:` 줄에 `esp_lcd`가 사라졌는지로 해야 한다.

---

## 2. Windows가 WinUSB를 안 붙임 — `ProblemCode 28`

장치는 열거되는데(`i2c-tiny-usb`, `0403:C631`) 드라이버가 안 붙고,
`CompatibleIds`에 `USB\MS_COMP_WINUSB`가 없었다.

### 검증하고 기각한 가설들

| 가설 | 어떻게 기각했나 |
| ------- | ------- |
| **WinUSB 드라이버 자체가 없다** (사용자가 메모리 무결성 이슈로 지웠을 가능성) | `C:\Windows\INF\winusb.inf`, `WinUSB.sys`, 드라이버 스토어 패키지, `WinUsb` 서비스 전부 정상 확인 |
| **Secure Boot / HVCI가 차단** | 코드 28은 "매칭되는 INF 없음"이지 서명 거부(39/52)가 아니다. WinUSB는 인박스 + MS 서명 + HVCI 호환. ESP32 secure boot도 꺼져 있었다(`CONFIG_SECURE_BOOT` not set — 잡힌 건 전부 `SOC_*` 능력 플래그) |
| **Windows 음성 캐시**(`usbflags`) | `bcdDevice`를 올려 새 캐시 키를 만들었는데도 그대로 28. 재삽입, 노드 제거로도 안 바뀜 |
| **`bcdUSB 0x0201`이 낮아서 BOS를 안 물어봄** | 근거 없음. `0x0210`으로 올렸지만 이것만으로는 안 붙었다 — 진짜 원인은 아래였다 |
| **Zadig의 `WCID? ❌`가 우리 디스크립터가 깨졌다는 증거** | 아니다. Zadig(libwdi)가 검사하는 건 **MS OS 1.0**(스트링 인덱스 `0xEE`)이다. 우리는 MS OS **2.0**(BOS 기반)만 구현했으므로 ❌가 뜨는 게 정상 |

### 진짜 원인

MS OS 2.0 디스크립터 셋을 이렇게 쌓았다:

```
set header → configuration subset → function subset → { WINUSB compat ID, ... }
```

**function subset 안의 compatible ID는 function PDO에 적용된다.** function PDO는
`usbccgp`가 붙는 **복합 장치에만** 존재한다. 이 장치는 인터페이스 1개,
`bDeviceClass 0`, IAD 없음 → **비복합**이라 `usbccgp`가 아예 안 붙는다. 따라서
compat ID가 적용될 대상이 없어 `MS_COMP_WINUSB`가 디바이스 노드에 도달하지 못한다.

**디스크립터는 구조적으로 완전히 유효했다.** 길이도 맞고 정적 어서션도 통과했다.
그래서 장치 쪽에서는 아무 이상이 안 보였다 — 이게 이 버그를 어렵게 만든 지점이다.

TinyUSB의 `webusb_serial` 예제를 그대로 따라간 것이 함정이었다. 그건 복합 장치라
subset이 맞다.

**해결:** feature를 set header 바로 아래(디바이스 스코프)로 올림. 즉시 바인딩됐다.

→ 현재 규칙: [`docs/USB_PROTOCOL.md`](../docs/USB_PROTOCOL.md) §WCID,
[`CLAUDE.md`](../CLAUDE.md) §Invariants

### 곁가지로 얻은 것

- **시리얼을 eFuse MAC에서 파생하도록 바꿨다.** Windows는 디바이스 노드를
  VID/PID/**시리얼**로 키잉하고 드라이버 판정·표시 이름을 거기 캐싱한다. Kconfig에
  상수를 박아두면 모든 보드가 같은 시리얼이라 한 호스트에서 충돌하고, udev도 안정적인
  `/dev/i2c-*` 심링크를 줄 수 없다. (원래 `"000001"`이었다.)
- `bcdDevice`는 `0x0201`로 올려뒀다. 이건 **수정이 아니라 이중 안전장치**다 —
  옛 빌드를 본 호스트의 `usbflags` 캐시를 피하는 용도.

---

## 3. I2C 슬레이브가 응답 안 함 (MPU6050)

버스는 셀프테스트에서 완벽했는데(`0b1101` = 외부 풀업 있음 + LOW로 끌 수 있음)
0x03~0x77 전 주소가 무응답이었다.

### 진행 순서와 깨달은 것

1. **처음엔 `ext_pullup=0`** — 외부 풀업 없음. 내부 ~45k만으로 돌던 상태.
2. IMU 전원이 UPS 배터리 오류로 안 들어가고 있었음. 전원 복구 후 `ext_pullup=1`로 바뀜
   → **모듈 전원 레일이 살아났다는 뜻.**
3. 그래도 무응답. **SDA/SCL 스왑을 의심해 바꿔 꽂았지만 양쪽 다 실패.**
4. **GND가 공통이 아니었다.** IMU를 별도 전원에서 먹이면서 두 전원의 접지를 본딩하지
   않았다.

### 여기서 배운 진단상의 함정 (중요)

- **풀업 셀프테스트는 GND 누락을 잡지 못한다.** GY-521의 풀업 저항은 모듈의 3.3V
  레일에 물려 있으므로, GND가 빠져 있어도 풀업은 SDA/SCL을 끌어올리고 ESP는 라인을
  LOW로 끌 수 있다 → 셀프테스트가 `0b1101`로 **완벽하게 통과한다.** 그런데 칩은
  기준 접지가 없어 ACK를 못 한다.
- **SDA/SCL 스왑도 셀프테스트로 못 잡는다.** 모듈이 두 라인 모두에 풀업을 달아놨으니
  뒤바꿔도 양쪽 다 `ext_pullup=1`이다. 물리적으로 바꿔 꽂아보는 수밖에 없다.
- **접지가 깨진 상태에서 한 스왑 테스트는 무효다.** 어느 방향이든 응답할 리 없으므로
  "스왑이 원인이 아니다"라는 결론을 내리면 안 된다. 접지부터 고치고 다시 해야 한다.

### `ESP_ERR_INVALID_STATE`(259)에 속지 말 것

CLAUDE.md는 이 코드를 "FSM이 꼬여 와이어를 안 건드린 경우"로 설명하고 있어서, 첫
전송부터 이게 나오자 드라이버 버그를 의심했다. **아니었다.**
`i2c_master_transmit()`은 결과가 `DONE`이 아니면 **전부** 이 코드로 뭉갠다
(`i2c_master.c`), 그리고 NAK는 `I2C_STATUS_ACK_ERROR`를 세운다. 즉 **평범한 주소
NAK의 반환값이 곧 `ESP_ERR_INVALID_STATE`다.** 슬레이브 없는 버스에서는 기대값.

→ 현재 규칙: [`CLAUDE.md`](../CLAUDE.md) §Invariants,
[`docs/BRINGUP.md`](../docs/BRINGUP.md) §Failure Modes

---

## 4. 덤으로 확인된 것

슬레이브가 하나도 없는 버스를 전 범위 스캔(≈117 NAK)했을 때 **유령 주소가 하나도
안 나왔다.** FSM 오염이 있었다면 잔여 바이트 때문에 없는 장치가 잡혔을 구간이므로,
"실패한 전송마다 버스 리셋"(R7) 불변식이 실기에서 절반 검증된 셈이다. 나머지 절반
(슬레이브가 실제로 검출·판독되는 것)은 아직.
