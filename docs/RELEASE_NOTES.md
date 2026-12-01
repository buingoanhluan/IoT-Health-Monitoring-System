# Portfolio packaging notes

- Source priority: Final_Project.zip for firmware, web, Python analyzer, utility scripts and report. Earlier archive used only for missing PlatformIO configuration and RTC utility.
- Credential values removed from C++, Python and JavaScript; service account JSON and access-link file excluded. Browser chat routed through a new optional local proxy. Simulator now includes packet IDs; invite code generation uses Python secrets.
- Report pages and figures selected for publication; full original documents kept outside the repository. No source code for a locally trained LSTM or Isolation Forest was present.
- Static checks: all Python files parsed, all JavaScript files passed `node --check`, Markdown local links checked, repository scanned for known original credential strings and private-key markers. This is not a comprehensive security audit. No firmware build, live cloud connection, model call, or physical test was performed.
