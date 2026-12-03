#pragma once

#include <memory>

#include <commonhead/viewmodels/AccountViewModel/IAccountViewModel.h>
#include <commonhead/viewmodels/AccountViewModel/AccountViewModelImplExport.h>

namespace commonHead::viewModels::impl{

ACCOUNT_VIEW_MODEL_IMPL_API std::shared_ptr<IAccountViewModel> createAccountViewModel(
    commonHead::ICommonHeadFrameworkWptr commonHeadFramework);

}
