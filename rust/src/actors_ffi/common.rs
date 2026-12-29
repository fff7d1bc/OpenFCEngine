//! Synchronous delivery of ordinary actor messages. Only the matching
//! method can inspect a borrowed setup, packet or impact payload.
use super::{Call, damage::receive};
use crate::{actors::messages::method::Action, damage::Recipient, records::Records};

fn deliver(r: Records<'_>, message: Call) -> u32 {
    match message.kind().common(r, message.actor, message.argument) {
        Action::Return(value) => value,
        Action::Receive => receive(r, message, Recipient::Ordinary),
        Action::Initialize => {
            message.initialize(r);
            0
        }
        Action::Draw => super::drawing::model(r, message.actor, 1).into(),
        Action::End => super::death::end(r, message.actor),
    }
}

impl Call<'_> {
    pub(super) fn references(self, r: Records<'_>) -> u32 {
        self.setup_record()
            .map_or_else(|| r.u32(self.argument + 4), |s| s.references)
    }

    pub(super) fn definition(self, r: Records<'_>) -> u32 {
        self.setup_record()
            .map_or_else(|| r.u32(self.argument + 8), |s| s.definition)
    }

    #[cfg(not(feature = "module-tests"))]
    pub(super) fn common(self, r: Records<'_>) -> u32 {
        deliver(r, self)
    }

    #[cfg(feature = "module-tests")]
    pub(super) fn common(self, _: Records<'_>) -> u32 {
        crate::module_tests::messages::common(self)
    }
}

// Linked fixtures can observe a forward and delegate to the real handler.
// In the player the common path is local for every migrated class.
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_common_actor_method")]
extern "C" fn fc_common_actor_method(message: Call) -> u32 {
    // SAFETY: the caller owns the payload throughout synchronous delivery.
    unsafe { crate::records::enter(|r| deliver(r, message)) }
}
