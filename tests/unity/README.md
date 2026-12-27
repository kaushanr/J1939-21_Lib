# Unity (ThrowTheSwitch) Setup

Drop the 3 official Unity source files into this directory:

- `unity.c`
- `unity.h`
- `unity_internals.h`

Download them from the official repository (replace `v2.6.0` with any release tag if desired):

```bash
curl -fsSL https://raw.githubusercontent.com/ThrowTheSwitch/Unity/v2.6.0/src/unity.c -o unity.c
curl -fsSL https://raw.githubusercontent.com/ThrowTheSwitch/Unity/v2.6.0/src/unity.h -o unity.h
curl -fsSL https://raw.githubusercontent.com/ThrowTheSwitch/Unity/v2.6.0/src/unity_internals.h -o unity_internals.h
```

Then build and run the tests from the repository root:

```bash
make test
```
