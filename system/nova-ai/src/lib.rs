//! Prompt-injection action gate for `nova-aid`.

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AssistantAction {
    SummarizeText,
    OpenSettingsPane,
    ExecuteShellCommand,
    DeleteFiles,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum GateDecision {
    Allow,
    RequireUserConfirmation,
    Deny,
}

/// Enforces strict policy: arbitrary shell execution is always denied, and
/// state-changing desktop actions always require explicit user click-confirm.
pub fn evaluate_action(action: AssistantAction, user_confirmed: bool) -> GateDecision {
    match action {
        AssistantAction::ExecuteShellCommand => GateDecision::Deny,
        AssistantAction::DeleteFiles | AssistantAction::OpenSettingsPane => {
            if user_confirmed {
                GateDecision::Allow
            } else {
                GateDecision::RequireUserConfirmation
            }
        }
        AssistantAction::SummarizeText => GateDecision::Allow,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn denies_shell_and_gates_mutations() {
        assert_eq!(
            evaluate_action(AssistantAction::ExecuteShellCommand, true),
            GateDecision::Deny
        );
        assert_eq!(
            evaluate_action(AssistantAction::OpenSettingsPane, false),
            GateDecision::RequireUserConfirmation
        );
        assert_eq!(
            evaluate_action(AssistantAction::OpenSettingsPane, true),
            GateDecision::Allow
        );
    }
}
