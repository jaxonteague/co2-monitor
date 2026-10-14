# Collaboration preferences

- Suggest Git commits and pushes when the project reaches a functional milestone
  (for example, a validated build, successful peripheral bring-up, working
  display, BLE integration, or verified power management).
- Explain briefly what the checkpoint captures and propose a clear commit message.
- Suggest a commit before substantial changes when a working state should be saved.
- These suggestions do not authorize automatic commits or pushes; perform them
  when the user requests or otherwise authorizes them.
- Distinguish compile validation from validation on the actual hardware.

# Address naming

- Use existing devicetree definitions for I2C device addresses when native drivers
  already consume them; do not duplicate them in application code.
- Define any additional I2C device addresses and raw register block/offset
  addresses as named constants at the top of the corresponding C or header file.
  Do not embed address literals inside functions.
