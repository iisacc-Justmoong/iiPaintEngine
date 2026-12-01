# Layer compositing (0.4.1)

`compositeRasterPixel(source, backdrop, mode, opacity, noiseKey)` accepts straight ARGB32 and returns straight ARGB32. RGB arithmetic uses encoded channels, without an ICC or linear-light conversion. Source-over weights the source-only, overlapping and backdrop-only portions independently; a transparent backdrop never darkens a Multiply layer. Zero output alpha has canonical zero RGB. DestinationOut remains available as an erasing operator.

Pixel-layer modes are Normal (`SourceOver`), Dissolve, Darken, Multiply, ColorBurn, LinearBurn, DarkerColor, Lighten, Screen, ColorDodge, LinearDodge, LighterColor, Overlay, SoftLight, HardLight, VividLight, LinearLight, PinLight, HardMix, Difference, Exclusion, Subtract, Divide, Hue, Saturation, Color and Luminosity. Existing enum values are preserved. Nonseparable modes use the W3C luminosity and saturation operations; DarkerColor/LighterColor select a complete RGB triple by channel sum. Dissolve hashes the caller-provided coordinate key, produces binary source coverage, and is repeatable. Callers rendering regions must supply stable document-coordinate keys.

The alpha and separable/nonseparable definitions follow [W3C Compositing and Blending](https://www.w3.org/TR/compositing-1/). Hard Mix uses the [Adobe channel-sum rule](https://helpx.adobe.com/photoshop/desktop/repair-retouch/adjust-light-tone/blending-mode-descriptions.html): sums at least 255 produce 255, including equality. All 65,536 channel pairs are tested. The remaining arithmetic modes implement documented RGB operations; exact Photoshop color-managed, 16-bit, HDR and special Fill-slider arithmetic is not claimed. The layer API does not extend the brush stroke blend-mode subset.

`compositeLayerStack` renders contiguous clipping chains against their base shape, including its pixel mask. Clipped layers cannot pick up opacity from unrelated background layers. Children blend within that shape without increasing its alpha; base opacity and mode are applied to the completed chain. A hidden base suppresses its clipped children, and an orphan clipped layer contributes nothing. Nested pixel groups retain their isolated child composition.

`LayerBlendModesTest` checks all 27 modes over transparent backdrops, reference arithmetic, endpoint ordering, nonseparable results, partial-alpha overlap and deterministic Dissolve. `LayerCompositingContractTest` checks masks, groups and clipping. This is CPU pixel evidence, not GPU shader or Photoshop GUI parity.

## Layer compositing for full-opacity layers

`compositeRasterPixel` uses the source alpha byte directly for Normal (`SourceOver`) at unit layer opacity. A zero-alpha source leaves the backdrop intact and a fully opaque source replaces it. A translucent source over an opaque backdrop uses integer-weighted RGB channels with the same nearest-byte rounding. Two translucent pixels, fractional layer opacity and other blend modes still use the general compositor.

`LayerCompositingContractTest` checks all 256 source alpha values and all 65,536 source/backdrop channel pairs over an opaque backdrop against an independent reference. The three packed channels use different values.

## OpenPBR 외부 재질 연결 설계

외부 표면 재질 교환은 [OpenPBR 공통 스키마 설계](../../docs/Architecture/MaterialExchange.md)를 따른다. 대상 표면 파라미터는 OpenPBR 1.1.2의 식별자와 일대일 대응하며 브러시의 `BrushMaterial`은 획 시뮬레이션 설정으로 남는다. 현재 엔진의 인코딩 RGB와 straight ARGB32 합성은 OpenPBR 선형 색·HDR·고정밀 수치의 보존을 보장하지 않는다. 색·단위·채널 계약과 변환은 호스트가 명시하며 지원하지 않는 입력은 원본과 진단을 보존한다. 이 연결, 색 변환 및 OpenPBR 셰이더는 아직 구현되지 않았다.
