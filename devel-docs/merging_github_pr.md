# Ensure master is up-to-date
git checkout master
git pull --rebase origin master

# Create and switch to a testing branch
git checkout -b local_testing

# Fetch and checkout the PR: "25" is the pull request number.
git fetch github pull/25/head:pr_25
git merge pr_25  # Merge PR into local_testing

# Resolve conflicts if any, then test the codebase
# Make changes if needed
git add <files>  # Stage any new or modified files
git commit -m "Applied fixes during PR testing"

# Switch back to master and merge the tested changes
git checkout master
git merge local_testing  # No need for git commit -a unless resolving conflicts

# Push to origin
git push origin master

# (Optional) Push to github remote if maintaining a separate fork
git push github master
