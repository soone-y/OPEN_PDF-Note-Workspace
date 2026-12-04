#pragma once

// Outcome of deleting an empty, saved .clro note from the file list.
enum class EmptyClroDeleteResult { Deleted, NeedsSave, NotEligible, Failed };
