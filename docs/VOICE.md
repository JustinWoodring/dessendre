# Optional browser-local voice

Dessendre does not distribute the voice JavaScript bundle or model weights. When a visitor enables
voice on a browser with WebGPU, Dessendre fetches the module from [Liquid AI’s WebGPU demo](https://huggingface.co/spaces/LiquidAI/LFM3-Omni-2B-WebGPU)
at revision `9c2fb176f4c222da394e8037d3c0d0837f70b978`. The browser verifies the SHA-256 integrity
before loading the module. Model weights come from [Liquid AI’s GGUF repository](https://huggingface.co/LiquidAI/LFM3-Omni-2B-GGUF)
under the [LFM Open License](https://docs.liquid.ai/lfm/help/model-license.md). Neither is covered by Dessendre’s MIT license.

Inference runs in the browser. The demo module and weights require network access on first use;
subtitles and the text-based clerk still work if either download is blocked or WebGPU is unavailable.
Hosts with a Content Security Policy need to allow these upstream requests and `blob:` module scripts
to enable the optional voice feature.
