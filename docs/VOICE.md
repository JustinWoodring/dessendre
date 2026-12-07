# Optional browser-local voice

Dessendre does not distribute the voice JavaScript bundle or model weights. It fetches the module from
[Liquid AI's WebGPU demo](https://huggingface.co/spaces/LiquidAI/LFM3-Omni-2B-WebGPU)
at revision `9c2fb176f4c222da394e8037d3c0d0837f70b978` only once the visit has asked for the model:
the visitor turns the voice on or asks the guide a question (and a machine with the voice enabled
wakes it when the guide first speaks). Opening the conversation alone never starts a download — the
text-based clerk answers while the model is asleep.
The browser verifies the SHA-256 integrity before loading the module. Model weights come from
[Liquid AI's GGUF repository](https://huggingface.co/LiquidAI/LFM3-Omni-2B-GGUF)
under the [LFM Open License](https://docs.liquid.ai/lfm/help/model-license.md). Neither is covered by
Dessendre's MIT license.

Inference runs in the browser. The demo module and weights require network access on first use;
subtitles and the text-based clerk still work if either download is blocked or WebGPU is unavailable.
A world's `voice.enabledByDefault` setting applies outside iOS and Android. On iPhones, iPads
(including desktop browsing mode), and Android phones and tablets, voice starts off unless the
visitor has turned it on — and a phone never wakes the model on its own: not while the page loads,
not for a greeting, not when the conversation opens. The download starts only when the visitor
asks the guide a question or turns the voice on, because the weights are about 1.6 GB and a phone
that cannot spare the memory would be killed mid-visit. Browsers that report
`navigator.deviceMemory` below 4 GB are refused up front, and the clerk answers instead. Lines said
while the voice sleeps are remembered and spoken if it is woken later. Saved voice preferences take
precedence everywhere, and the voice default does not affect lo-fi music.

Hosts with a Content Security Policy need to allow these upstream requests and `blob:` module scripts
to enable the optional voice feature.
