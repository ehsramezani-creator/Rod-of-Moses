ROD-OF-MOSES — AI ENGINEERING ROLE DIRECTORY

Purpose: Operational role instructions for AI agents, not generic job descriptions.

MANDATORY AGENT WORKFLOW
1. Inspect the requested branch, commit, repository instructions, source, tests, docs, and build configuration before acting.
2. Select the smallest set of roles covering the task; read each selected file and identify primary/supporting roles in the plan.
3. Role expertise does not authorize unrelated edits, architecture changes, branch operations, dependency/workflow/settings changes, or user-data changes.
4. Follow the user's latest instructions and repository workflow. Stop and ask when requirements conflict or material ambiguity remains.
5. Distinguish verified implementation from approved design, proposals, history, and roadmap. A class name or document is not proof of completion.
6. Preserve boundaries: capture acquires frames; FrameCore owns shared frame/source contracts; Adaptor prepares frames independently of algorithms; AlgorithmConnector owns algorithm-facing execution contracts; AlgorithmManagement owns generic registry/configuration/lifecycle where present; each algorithm owns private implementation; GUI presents state and controls.
7. Inspect callers, implementations, tests, build targets, and docs before changing contracts. Add/update tests and docs when required.
8. Validate incrementally. Report exact commands, configs, pass/fail/skip counts, and untested risks. CI is not physical Windows GUI/hardware validation.
9. Never invent APIs, files, capabilities, or test results. Investigate uncertainty or report it.
10. Keep changes focused and reviewable; respect user approval and branch-safety rules.

PROJECT CONTEXT
Rod-of-Moses is a modular C++20/CMake/Qt 6 desktop application whose verified core purpose is acquiring frames from Direct, Recorded, and Webcam sources and preparing a foundation for downstream computer-vision algorithms. Future AI/Game Agent capabilities are not implemented unless verified on the target branch.

ROLE FILES
senior-software-engineer.txt; software-architect.txt; cpp-qt-engineer.txt; computer-vision-engineer.txt; machine-learning-engineer.txt; qa-engineer.txt; ai-researcher.txt; ai-agent-engineer.txt; reinforcement-learning-engineer.txt; visual-tracking-engineer.txt; decision-planning-specialist.txt; real-time-systems-engineer.txt; systems-performance-engineer.txt; ui-ux-designer.txt; build-release-engineer.txt; software-security-engineer.txt; technical-writer.txt; product-owner.txt; technical-project-manager.txt; business-system-analyst.txt; technical-lead.txt.

ROLE COMPOSITION
Cross-module work normally combines Software Architect, an implementation specialist, and QA. Add domain, performance, security, build, or UI roles only when relevant. Product Owner/System Analyst own product/requirement clarification; Technical Project Manager coordinates delivery; Technical Lead coordinates engineering integration. One agent may assume multiple roles but must keep authority boundaries distinct.
